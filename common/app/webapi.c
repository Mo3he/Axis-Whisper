/**
 * webapi - minimal HTTP API exposing transcriptions. See webapi.h.
 */

#include "webapi.h"
#include "settings.h"
#include "transcript.h"

#include <gio/gio.h>
#include <string.h>
#include <syslog.h>

/* A connected Server-Sent-Events client we push transcripts to. */
struct sse_client {
    GSocketConnection *conn;
    GOutputStream *out;
};

static GSocketService *g_service = NULL;
static GList *g_clients = NULL; /* struct sse_client* */
static guint g_heartbeat_id = 0;

/* Config (settings) server state; its port is the admin reverseProxy route. */
static guint16 g_config_port = 0;
static const char *const *g_setting_names = NULL;
static guint g_n_settings = 0;
static const char *const *g_secret_names = NULL;
static guint g_n_secret = 0;
static settings_secret_cb g_secret_cb = NULL;
static void *g_secret_user = NULL;
static webapi_apply_cb g_apply_cb = NULL;
static void *g_apply_user = NULL;

static gboolean is_secret_name(const char *name) {
    for (guint i = 0; i < g_n_secret; i++)
        if (g_strcmp0(name, g_secret_names[i]) == 0)
            return TRUE;
    return FALSE;
}

static gboolean is_setting_name(const char *name) {
    for (guint i = 0; i < g_n_settings; i++)
        if (g_strcmp0(name, g_setting_names[i]) == 0)
            return TRUE;
    return FALSE;
}

/* A page of another website can send a form with the login the browser keeps
 * for the camera, but a form can't add this header, and a script that adds it
 * needs a CORS preflight first, which is refused. */
#define ACTION_HEADER "X-Whisper-Action"
#define MAX_BODY 65536
#define MAX_HEADERS 100
#define REQUEST_TIMEOUT_SEC 30

struct req_ctx {
    GSocketConnection *conn;
    GDataInputStream *din;
    char *line; /* request line, cut into the path by on_request_line() */
    char *path;
    char *query; /* NULL without one */
    gboolean post;
    gboolean has_action;
    guint n_headers;
    gint64 body_len; /* -1 without a usable Content-Length */
    char *body;
};

static void client_free(struct sse_client *c) {
    if (c == NULL)
        return;
    g_io_stream_close(G_IO_STREAM(c->conn), NULL, NULL);
    g_object_unref(c->conn);
    g_free(c);
}

/* Best-effort blocking write of a small buffer. Returns FALSE on error. */
static gboolean write_all(GOutputStream *out, const char *data, gsize len) {
    return g_output_stream_write_all(out, data, len, NULL, NULL, NULL);
}

static guint16 conn_local_port(GSocketConnection *conn);

static void send_simple(GSocketConnection *conn,
                        const char *status,
                        const char *content_type,
                        const char *body) {
    GOutputStream *out = g_io_stream_get_output_stream(G_IO_STREAM(conn));
    gsize blen = body != NULL ? strlen(body) : 0;
    /* Pages of other sites may read the transcripts, not the settings. */
    gboolean config = conn_local_port(conn) == g_config_port;
    char *hdr = g_strdup_printf(
        "HTTP/1.1 %s\r\n"
        "Content-Type: %s\r\n"
        "Content-Length: %zu\r\n"
        "%s"
        "Cache-Control: no-store\r\n"
        "Connection: close\r\n"
        "\r\n",
        status,
        content_type,
        blen,
        config ? "" : "Access-Control-Allow-Origin: *\r\n");
    write_all(out, hdr, strlen(hdr));
    if (blen > 0)
        write_all(out, body, blen);
    g_free(hdr);
    g_io_stream_close(G_IO_STREAM(conn), NULL, NULL);
}

/* Push one transcript to every connected SSE client (main loop thread). */
static void sse_broadcast(const char *text,
                          gint64 ts_ms,
                          gboolean is_final,
                          void *user) {
    (void)user;
    if (g_clients == NULL)
        return;
    GString *ev = g_string_new("data: {\"text\":\"");
    transcript_json_escape(ev, text);
    g_string_append_printf(ev, "\",\"timestampMs\":%" G_GINT64_FORMAT
                               ",\"final\":%s}\n\n",
                           ts_ms, is_final ? "true" : "false");

    GList *dead = NULL;
    for (GList *l = g_clients; l != NULL; l = l->next) {
        struct sse_client *c = l->data;
        if (!write_all(c->out, ev->str, ev->len))
            dead = g_list_prepend(dead, c);
    }
    for (GList *l = dead; l != NULL; l = l->next) {
        g_clients = g_list_remove(g_clients, l->data);
        client_free(l->data);
    }
    g_list_free(dead);
    g_string_free(ev, TRUE);
}

/* Periodic SSE comment so dead connections are detected and reaped. */
static gboolean heartbeat_cb(gpointer user) {
    (void)user;
    GList *dead = NULL;
    for (GList *l = g_clients; l != NULL; l = l->next) {
        struct sse_client *c = l->data;
        if (!write_all(c->out, ":\n\n", 3))
            dead = g_list_prepend(dead, c);
    }
    for (GList *l = dead; l != NULL; l = l->next) {
        g_clients = g_list_remove(g_clients, l->data);
        client_free(l->data);
    }
    g_list_free(dead);
    return G_SOURCE_CONTINUE;
}

static void req_ctx_free(struct req_ctx *ctx, gboolean close_conn) {
    if (ctx == NULL)
        return;
    if (close_conn)
        g_io_stream_close(G_IO_STREAM(ctx->conn), NULL, NULL);
    if (ctx->din != NULL)
        g_object_unref(ctx->din);
    if (ctx->conn != NULL)
        g_object_unref(ctx->conn);
    g_free(ctx->line);
    g_free(ctx->body);
    g_free(ctx);
}

/* Local TCP port a connection arrived on, so we can tell the viewer API port
 * from the admin config port. */
static guint16 conn_local_port(GSocketConnection *conn) {
    GSocketAddress *la = g_socket_connection_get_local_address(conn, NULL);
    guint16 port = 0;
    if (la != NULL) {
        if (G_IS_INET_SOCKET_ADDRESS(la))
            port = g_inet_socket_address_get_port(G_INET_SOCKET_ADDRESS(la));
        g_object_unref(la);
    }
    return port;
}

/* Store the Name=value pairs of a form body, apply the live ones and save.
 * Names that are no setting are left out. */
static void update_settings(GSocketConnection *conn, char *body) {
    gchar **pairs = g_strsplit(g_strdelimit(body, "+", ' '), "&", -1);
    for (gchar **p = pairs; *p != NULL; p++) {
        char *eq = strchr(*p, '=');
        if (eq == NULL)
            continue;
        *eq = '\0';
        gchar *dk = g_uri_unescape_string(*p, NULL);
        gchar *dv = g_uri_unescape_string(eq + 1, NULL);
        /* Leave a password unchanged when the field is submitted empty
         * (the settings are listed without the current value). */
        if (is_setting_name(dk) && dv != NULL && !(dv[0] == '\0' && is_secret_name(dk))) {
            if (is_secret_name(dk))
                settings_store_secret(dk, dv, g_secret_cb, g_secret_user);
            else
                settings_set(dk, dv);
            if (g_apply_cb != NULL)
                g_apply_cb(dk, dv, g_apply_user);
        }
        g_free(dk);
        g_free(dv);
    }
    g_strfreev(pairs);
    gboolean ok = settings_save();
    send_simple(
        conn, ok ? "200 OK" : "500 Internal Server Error", "text/plain", ok ? "OK\n" : "could not save settings\n");
}

/* The admin settings endpoint: GET lists all settings as JSON, POST with the
 * action header changes the given ones. */
static void handle_config(struct req_ctx *ctx) {
    if (ctx->post) {
        if (!ctx->has_action) {
            syslog(LOG_WARNING, "rejected POST without " ACTION_HEADER);
            send_simple(ctx->conn, "403 Forbidden", "text/plain", "missing header " ACTION_HEADER ": save\n");
            return;
        }
        update_settings(ctx->conn, ctx->body);
        return;
    }

    /* Changes by GET worked up to 1.9.6-2. */
    gchar **pairs = g_strsplit(ctx->query != NULL ? ctx->query : "", "&", -1);
    gboolean list = TRUE;
    for (gchar **p = pairs; *p != NULL; p++)
        if (g_str_has_prefix(*p, "action="))
            list = strcmp(*p, "action=list") == 0;
    g_strfreev(pairs);
    if (!list) {
        send_simple(
            ctx->conn,
            "405 Method Not Allowed",
            "text/plain",
            "change settings with POST and the header " ACTION_HEADER ": save\n");
        return;
    }
    GString *body = g_string_new(NULL);
    settings_to_json(body, g_setting_names, g_n_settings, g_secret_names, g_n_secret);
    send_simple(ctx->conn, "200 OK", "application/json", body->str);
    g_string_free(body, TRUE);
}

/* Answer a request that was read completely, and free it. */
static void handle_request(struct req_ctx *ctx) {
    const char *path = ctx->path;

    /* Settings endpoint: only honoured on the admin config port so a viewer
     * cannot reach it through the viewer API reverseProxy route. */
    if (conn_local_port(ctx->conn) == g_config_port &&
        g_str_has_suffix(path, "/settings")) {
        handle_config(ctx);
        req_ctx_free(ctx, FALSE);
        return;
    }

    if (g_str_has_suffix(path, "/stream")) {
        g_socket_set_timeout(g_socket_connection_get_socket(ctx->conn), 0);
        GOutputStream *out =
            g_io_stream_get_output_stream(G_IO_STREAM(ctx->conn));
        const char *hdr = "HTTP/1.1 200 OK\r\n"
                          "Content-Type: text/event-stream\r\n"
                          "Access-Control-Allow-Origin: *\r\n"
                          "Cache-Control: no-store\r\n"
                          "Connection: keep-alive\r\n"
                          "\r\n";
        if (write_all(out, hdr, strlen(hdr))) {
            struct sse_client *c = g_new0(struct sse_client, 1);
            c->conn = g_object_ref(ctx->conn);
            c->out = out;
            g_clients = g_list_prepend(g_clients, c);
            /* Prime the stream with the current transcript. */
            GString *ev = g_string_new("data: ");
            transcript_latest_json(ev);
            g_string_append(ev, "\n\n");
            if (!write_all(out, ev->str, ev->len)) {
                g_clients = g_list_remove(g_clients, c);
                client_free(c);
            }
            g_string_free(ev, TRUE);
        }
        req_ctx_free(ctx, FALSE); /* connection kept open for SSE */
        return;
    }

    if (g_str_has_suffix(path, "/latest")) {
        GString *body = g_string_new(NULL);
        transcript_latest_json(body);
        send_simple(ctx->conn, "200 OK", "application/json", body->str);
        g_string_free(body, TRUE);
    } else if (g_str_has_suffix(path, "/history")) {
        GString *body = g_string_new(NULL);
        transcript_history_json(body);
        send_simple(ctx->conn, "200 OK", "application/json", body->str);
        g_string_free(body, TRUE);
    } else if (g_str_has_suffix(path, "/api") || g_str_has_suffix(path, "/") ||
               g_str_has_suffix(path, "/api/")) {
        send_simple(ctx->conn, "200 OK", "application/json",
                    "{\"endpoints\":[\"latest\",\"history\",\"stream\"]}");
    } else {
        send_simple(ctx->conn, "404 Not Found", "application/json",
                    "{\"error\":\"not found\"}");
    }

    req_ctx_free(ctx, FALSE);
}

static void on_body(GObject *source, GAsyncResult *res, gpointer user) {
    struct req_ctx *ctx = user;
    gsize got = 0;
    if (!g_input_stream_read_all_finish(G_INPUT_STREAM(source), res, &got, NULL) || got != (gsize)ctx->body_len) {
        req_ctx_free(ctx, TRUE);
        return;
    }
    handle_request(ctx);
}

/* All headers are read: go on with the body of a POST, or answer. */
static void on_headers_done(struct req_ctx *ctx) {
    if (!ctx->post) {
        handle_request(ctx);
        return;
    }
    if (conn_local_port(ctx->conn) != g_config_port) {
        send_simple(ctx->conn, "405 Method Not Allowed", "text/plain", "only GET is supported\n");
        req_ctx_free(ctx, FALSE);
        return;
    }
    if (ctx->body_len < 0 || ctx->body_len > MAX_BODY) {
        send_simple(
            ctx->conn,
            ctx->body_len < 0 ? "411 Length Required" : "413 Content Too Large",
            "text/plain",
            "unusable Content-Length\n");
        req_ctx_free(ctx, FALSE);
        return;
    }
    ctx->body = g_malloc0(ctx->body_len + 1);
    g_input_stream_read_all_async(
        G_INPUT_STREAM(ctx->din), ctx->body, ctx->body_len, G_PRIORITY_DEFAULT, NULL, on_body, ctx);
}

static void on_header_line(GObject *source, GAsyncResult *res, gpointer user) {
    (void)source;
    struct req_ctx *ctx = user;
    char *line = g_data_input_stream_read_line_finish(ctx->din, res, NULL, NULL);
    if (line == NULL || ++ctx->n_headers > MAX_HEADERS) {
        g_free(line);
        req_ctx_free(ctx, TRUE);
        return;
    }
    if (line[0] == '\0') {
        g_free(line);
        on_headers_done(ctx);
        return;
    }
    char *colon = strchr(line, ':');
    if (colon != NULL) {
        *colon = '\0';
        const char *value = g_strstrip(colon + 1);
        if (g_ascii_strcasecmp(line, ACTION_HEADER) == 0)
            ctx->has_action = value[0] != '\0';
        else if (
            g_ascii_strcasecmp(line, "Content-Length") == 0 &&
            !g_ascii_string_to_signed(value, 10, 0, G_MAXINT64, &ctx->body_len, NULL))
            ctx->body_len = -1;
    }
    g_free(line);
    g_data_input_stream_read_line_async(ctx->din, G_PRIORITY_DEFAULT, NULL, on_header_line, ctx);
}

static void on_request_line(GObject *source, GAsyncResult *res, gpointer user) {
    (void)source;
    struct req_ctx *ctx = user;
    char *line = g_data_input_stream_read_line_finish(ctx->din, res, NULL, NULL);
    if (line == NULL) {
        req_ctx_free(ctx, TRUE);
        return;
    }
    ctx->line = line;

    /* "GET <path> HTTP/1.1". Routing is by suffix so it works regardless of
     * how the reverse proxy rewrites the path prefix. */
    ctx->post = strncmp(line, "POST ", 5) == 0;
    if (!ctx->post && strncmp(line, "GET ", 4) != 0) {
        send_simple(ctx->conn, "405 Method Not Allowed", "text/plain", "only GET and POST are supported\n");
        req_ctx_free(ctx, FALSE);
        return;
    }
    ctx->path = line + (ctx->post ? 5 : 4);
    char *sp = strchr(ctx->path, ' ');
    if (sp != NULL)
        *sp = '\0';
    char *q = strchr(ctx->path, '?');
    if (q != NULL) {
        *q = '\0';
        ctx->query = q + 1;
    }
    ctx->body_len = -1;
    g_data_input_stream_read_line_async(ctx->din, G_PRIORITY_DEFAULT, NULL, on_header_line, ctx);
}

static gboolean on_incoming(GSocketService *service,
                            GSocketConnection *connection,
                            GObject *source_object,
                            gpointer user_data) {
    (void)service;
    (void)source_object;
    (void)user_data;

    struct req_ctx *ctx = g_new0(struct req_ctx, 1);
    ctx->conn = g_object_ref(connection);
    /* A client that stops half way must not keep its request forever. */
    g_socket_set_timeout(g_socket_connection_get_socket(connection), REQUEST_TIMEOUT_SEC);
    GInputStream *in = g_io_stream_get_input_stream(G_IO_STREAM(connection));
    ctx->din = g_data_input_stream_new(in);
    g_data_input_stream_set_newline_type(ctx->din,
                                         G_DATA_STREAM_NEWLINE_TYPE_ANY);
    g_data_input_stream_read_line_async(ctx->din, G_PRIORITY_DEFAULT, NULL,
                                        on_request_line, ctx);
    return TRUE; /* handled */
}

gboolean webapi_start(guint16 api_port, gboolean api_enabled,
                      guint16 config_port, const char *const *setting_names,
                      guint n_settings, const char *const *secret_names,
                      guint n_secret, settings_secret_cb secret_cb,
                      void *secret_user, webapi_apply_cb apply_cb,
                      void *apply_user) {
    g_config_port = config_port;
    g_setting_names = setting_names;
    g_n_settings = n_settings;
    g_secret_names = secret_names;
    g_n_secret = n_secret;
    g_secret_cb = secret_cb;
    g_secret_user = secret_user;
    g_apply_cb = apply_cb;
    g_apply_user = apply_user;

    GError *err = NULL;
    g_service = g_socket_service_new();

    /* Config server (admin route): always listen so the Settings page works
     * even when the transcription API is disabled. */
    if (config_port != 0) {
        GInetAddress *caddr = g_inet_address_new_from_string("127.0.0.1");
        GSocketAddress *csaddr = g_inet_socket_address_new(caddr, config_port);
        gboolean cok = g_socket_listener_add_address(
            G_SOCKET_LISTENER(g_service), csaddr, G_SOCKET_TYPE_STREAM,
            G_SOCKET_PROTOCOL_TCP, NULL, NULL, &err);
        g_object_unref(csaddr);
        g_object_unref(caddr);
        if (!cok) {
            syslog(LOG_ERR, "config server: cannot listen on 127.0.0.1:%u: %s",
                   config_port, err != NULL ? err->message : "unknown");
            g_clear_error(&err);
        } else {
            syslog(LOG_INFO, "settings config server on 127.0.0.1:%u",
                   config_port);
        }
    }

    if (!api_enabled) {
        syslog(LOG_INFO, "transcription HTTP API disabled");
        g_signal_connect(g_service, "incoming", G_CALLBACK(on_incoming), NULL);
        g_socket_service_start(g_service);
        return TRUE;
    }

    GInetAddress *addr = g_inet_address_new_from_string("127.0.0.1");
    GSocketAddress *saddr = g_inet_socket_address_new(addr, api_port);
    gboolean ok = g_socket_listener_add_address(
        G_SOCKET_LISTENER(g_service), saddr, G_SOCKET_TYPE_STREAM,
        G_SOCKET_PROTOCOL_TCP, NULL, NULL, &err);
    g_object_unref(saddr);
    g_object_unref(addr);
    if (!ok) {
        syslog(LOG_ERR, "HTTP API: cannot listen on 127.0.0.1:%u: %s", api_port,
               err != NULL ? err->message : "unknown");
        g_clear_error(&err);
    }

    g_signal_connect(g_service, "incoming", G_CALLBACK(on_incoming), NULL);
    g_socket_service_start(g_service);
    transcript_subscribe(sse_broadcast, NULL);
    g_heartbeat_id = g_timeout_add_seconds(15, heartbeat_cb, NULL);
    syslog(LOG_INFO, "transcription HTTP API listening on 127.0.0.1:%u",
           api_port);
    return TRUE;
}

void webapi_stop(void) {
    if (g_heartbeat_id != 0) {
        g_source_remove(g_heartbeat_id);
        g_heartbeat_id = 0;
    }
    if (g_service != NULL) {
        g_socket_service_stop(g_service);
        g_clear_object(&g_service);
    }
    g_list_free_full(g_clients, (GDestroyNotify)client_free);
    g_clients = NULL;
}
