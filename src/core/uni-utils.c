/*
 * Universal Linux Installer — misc utilities implementation
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "uni-utils.h"
#include "uni-log.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

/* ------------------------------------------------------------------ */
/* Subprocess helpers                                                  */
/* ------------------------------------------------------------------ */

char *uni_run_capture(const char **argv, int *exit_status, GError **error)
{
    g_return_val_if_fail(argv != NULL && argv[0] != NULL, NULL);

    char *std_out = NULL;
    char *std_err = NULL;
    GError *spawn_error = NULL;
    int status = -1;

    gboolean spawned = g_spawn_sync(NULL,
                                    (char **)argv,
                                    NULL,
                                    G_SPAWN_SEARCH_PATH,
                                    NULL, NULL,
                                    &std_out,
                                    &std_err,
                                    &status,
                                    &spawn_error);
    if (std_err && std_err[0] != '\0')
        LOGD("%s: %s", argv[0], std_err);
    if (!spawned) {
        g_set_error(error, G_SHELL_ERROR, G_SHELL_ERROR_FAILED,
                    "Failed to run '%s': %s", argv[0],
                    spawn_error ? spawn_error->message : "unknown error");
        g_clear_error(&spawn_error);
        g_free(std_out);
        g_free(std_err);
        return NULL;
    }
    if (exit_status) {
        /* g_spawn_sync returns the raw wait status; decode it so callers
           see the actual exit code (3, not 768). */
        *exit_status = WIFEXITED(status) ? WEXITSTATUS(status) : status;
    }
    if (std_out) {
        gsize len = strlen(std_out);
        while (len > 0 && std_out[len-1] == '\n')
            std_out[--len] = '\0';
    }
    g_free(std_err);
    return std_out ? std_out : g_strdup("");
}

struct StreamCtx {
    GMainLoop *loop;
    gboolean   success;
};

static void stream_child_watch_cb(GPid pid, int status, gpointer user_data)
{
    struct StreamCtx *ctx = user_data;
    ctx->success = (status == 0);
    g_spawn_close_pid(pid);
    g_main_loop_quit(ctx->loop);
}

static gboolean stream_read_cb(GIOChannel *channel, GIOCondition cond, gpointer user_data)
{
    (void)user_data;
    gchar *line = NULL;
    gsize len = 0;
    GError *err = NULL;

    while (g_io_channel_read_line(channel, &line, &len, NULL, &err) == G_IO_STATUS_NORMAL) {
        if (line) {
            if (len > 0 && line[len-1] == '\n') line[len-1] = '\0';
            LOGI("  %s", line);
            g_free(line);
        }
    }
    if (err) g_error_free(err);
    if (cond & G_IO_HUP)
        return FALSE;
    return TRUE;
}

bool uni_run_stream(const char **argv, const char *working_dir, GError **error)
{
    g_return_val_if_fail(argv && argv[0], false);

    GPid pid;
    gint out_fd = -1;
    GError *spawn_err = NULL;

    gboolean ok = g_spawn_async_with_pipes(
        working_dir,
        (char **)argv,
        NULL,
        G_SPAWN_SEARCH_PATH | G_SPAWN_DO_NOT_REAP_CHILD,
        NULL, NULL,
        &pid,
        NULL,
        &out_fd,
        NULL,
        &spawn_err);

    if (!ok) {
        g_set_error(error, G_SHELL_ERROR, G_SHELL_ERROR_FAILED,
                    "Failed to run '%s': %s", argv[0], spawn_err->message);
        g_error_free(spawn_err);
        return false;
    }

    struct StreamCtx ctx = {0};
    ctx.loop = g_main_loop_new(NULL, FALSE);

    g_child_watch_add(pid, stream_child_watch_cb, &ctx);

    GIOChannel *channel = g_io_channel_unix_new(out_fd);
    g_io_channel_set_flags(channel, G_IO_FLAG_NONBLOCK, NULL);
    g_io_add_watch(channel, G_IO_IN | G_IO_HUP, stream_read_cb, NULL);

    g_main_loop_run(ctx.loop);
    g_main_loop_unref(ctx.loop);
    g_io_channel_unref(channel);
    close(out_fd);

    if (!ctx.success) {
        g_set_error(error, G_SHELL_ERROR, G_SHELL_ERROR_FAILED,
                    "'%s' exited with a non-zero status", argv[0]);
        return false;
    }
    return true;
}

char **uni_argv_parse(const char *cmdline)
{
    return g_strsplit_set(cmdline, " \t", -1);
}

char *uni_format_size(guint64 bytes)
{
    const char *unit = "B";
    double v = (double)bytes;
    if (v >= 1024.0 * 1024.0 * 1024.0 * 1024.0) {
        v /= 1024.0 * 1024.0 * 1024.0 * 1024.0; unit = "TiB";
    } else if (v >= 1024.0 * 1024.0 * 1024.0) {
        v /= 1024.0 * 1024.0 * 1024.0; unit = "GiB";
    } else if (v >= 1024.0 * 1024.0) {
        v /= 1024.0 * 1024.0; unit = "MiB";
    } else if (v >= 1024.0) {
        v /= 1024.0; unit = "KiB";
    }
    return g_strdup_printf("%.1f %s", v, unit);
}

char *uni_read_first_line(const char *path)
{
    gchar *content = NULL;
    if (!g_file_get_contents(path, &content, NULL, NULL))
        return NULL;
    char *nl = strchr(content, '\n');
    if (nl) *nl = '\0';
    return content;
}

bool uni_file_exists(const char *path)
{
    return g_file_test(path, G_FILE_TEST_IS_REGULAR);
}

bool uni_program_exists(const char *prog)
{
    gchar *p = g_find_program_in_path(prog);
    if (p) {
        g_free(p);
        return true;
    }
    return false;
}

char *uni_shell_escape(const char *s)
{
    if (!s) return g_strdup("''");
    GString *out = g_string_sized_new(strlen(s) + 2);
    g_string_append_c(out, '\'');
    for (const char *p = s; *p; p++) {
        if (*p == '\'')
            g_string_append(out, "'\\''");
        else
            g_string_append_c(out, *p);
    }
    g_string_append_c(out, '\'');
    return g_string_free(out, FALSE);
}

bool uni_username_valid(const char *username, char **reason)
{
    if (reason) *reason = NULL;

    if (!username || !*username) {
        if (reason) *reason = g_strdup("Username cannot be empty");
        return false;
    }
    gsize len = strlen(username);
    if (len > 32) {
        if (reason) *reason = g_strdup("Username must be 32 characters or fewer");
        return false;
    }
    if (!(isalpha((unsigned char)username[0])) && username[0] != '_') {
        if (reason) *reason = g_strdup("Username must start with a letter or underscore");
        return false;
    }
    for (gsize i = 0; i < len; i++) {
        char c = username[i];
        if (!(isalnum((unsigned char)c) || c == '-' || c == '_' || c == '.')) {
            if (reason) *reason = g_strdup_printf(
                "Username may only contain letters, digits, '-', '_' and '.' (found '%c')", c);
            return false;
        }
    }
    /* First char must not be a digit either (isalpha covers it above). */
    return true;
}

bool uni_hostname_valid(const char *hostname, char **reason)
{
    if (reason) *reason = NULL;
    if (!hostname || !*hostname) {
        if (reason) *reason = g_strdup("Hostname cannot be empty");
        return false;
    }
    gsize len = strlen(hostname);
    if (len > 63) {
        if (reason) *reason = g_strdup("Hostname must be 63 characters or fewer");
        return false;
    }
    if (hostname[0] == '-' || hostname[len-1] == '-') {
        if (reason) *reason = g_strdup("Hostname must not start or end with '-'");
        return false;
    }
    for (gsize i = 0; i < len; i++) {
        char c = hostname[i];
        if (!(isalnum((unsigned char)c) || c == '-')) {
            if (reason) *reason = g_strdup_printf(
                "Hostname may only contain letters, digits and '-' (found '%c')", c);
            return false;
        }
    }
    return true;
}

int uni_password_strength(const char *pw)
{
    if (!pw || !*pw) return 0;
    int score = 0;
    gsize len = strlen(pw);
    bool has_lower = false, has_upper = false, has_digit = false, has_other = false;
    for (const char *p = pw; *p; p++) {
        if (islower((unsigned char)*p)) has_lower = true;
        else if (isupper((unsigned char)*p)) has_upper = true;
        else if (isdigit((unsigned char)*p)) has_digit = true;
        else has_other = true;
    }
    if (len >= 8)  score++;
    if (len >= 12) score++;
    if ((has_lower && has_upper) || (has_lower && has_digit) ||
        (has_upper && has_digit)) score++;
    if (has_other) score++;
    return score;
}

int uni_version_cmp(const char *a, const char *b)
{
    /* Both must be non-NULL. */
    if (!a) return b ? -1 : 0;
    if (!b) return 1;

    const char *pa = a, *pb = b;
    while (*pa || *pb) {
        /* Skip any non-digit separators identically. */
        while (*pa && !isdigit((unsigned char)*pa)) pa++;
        while (*pb && !isdigit((unsigned char)*pb)) pb++;
        if (!*pa && !*pb) break;
        if (!*pa) return -1;
        if (!*pb) return 1;

        /* Parse the numeric run on both sides. */
        long na = strtol(pa, (char **)&pa, 10);
        long nb = strtol(pb, (char **)&pb, 10);
        if (na != nb)
            return na < nb ? -1 : 1;
    }
    return 0;
}

bool uni_fetch_url(const char *url, const char *dest, GError **error)
{
    const char *argv[] = {"curl", "-fsSL", "--retry", "3", "-o", dest, url, NULL};
    if (uni_program_exists("curl"))
        return uni_run_stream(argv, NULL, error);
    const char *argv_w[] = {"wget", "-q", "--tries=3", "-O", dest, url, NULL};
    if (uni_program_exists("wget"))
        return uni_run_stream(argv_w, NULL, error);
    g_set_error(error, G_SHELL_ERROR, G_SHELL_ERROR_FAILED,
                "Neither curl nor wget is available to download %s", url);
    return false;
}

guint64 uni_total_memory_kib(void)
{
    char *line = uni_read_first_line("/proc/meminfo");
    if (!line) return 0;
    guint64 kb = 0;
    sscanf(line, "MemTotal: %lu kB", (unsigned long *)&kb);
    g_free(line);
    return kb;
}

bool uni_am_root(void)
{
    return geteuid() == 0;
}
