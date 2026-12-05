/*
 * Universal Linux Installer — logging implementation
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "uni-log.h"

#include <stdarg.h>
#include <string.h>
#include <time.h>

static FILE *log_fp = NULL;
static GMutex log_mutex;
static UniLogLineFunc line_cb = NULL;
static gpointer line_cb_data = NULL;

void uni_log_init(const char *log_file_path)
{
    g_mutex_lock(&log_mutex);
    if (log_fp) {
        fclose(log_fp);
        log_fp = NULL;
    }
    if (log_file_path) {
        log_fp = fopen(log_file_path, "a");
        /* If the log file cannot be opened we still log to stderr. */
    }
    g_mutex_unlock(&log_mutex);
}

void uni_log_close(void)
{
    g_mutex_lock(&log_mutex);
    if (log_fp) {
        fclose(log_fp);
        log_fp = NULL;
    }
    g_mutex_unlock(&log_mutex);
}

const char *uni_log_level_name(UniLogLevel level)
{
    switch (level) {
    case UNI_LOG_DEBUG: return "DEBUG";
    case UNI_LOG_INFO:  return "INFO ";
    case UNI_LOG_WARN:  return "WARN ";
    case UNI_LOG_ERROR: return "ERROR";
    default:            return "?????";
    }
}

void uni_log(UniLogLevel level, const char *fmt, ...)
{
    char stamp[32];
    time_t now = time(NULL);
    struct tm tm_buf;
    va_list ap;
    char *msg = NULL;

    localtime_r(&now, &tm_buf);
    strftime(stamp, sizeof(stamp), "%Y-%m-%d %H:%M:%S", &tm_buf);

    va_start(ap, fmt);
    msg = g_strdup_vprintf(fmt, ap);
    va_end(ap);
    if (!msg)
        return;

    g_mutex_lock(&log_mutex);
    const char *name = uni_log_level_name(level);
    fprintf(stderr, "[%s] %s %s\n", stamp, name, msg);
    if (log_fp)
        fprintf(log_fp, "[%s] %s %s\n", stamp, name, msg);
    g_mutex_unlock(&log_mutex);

    if (line_cb) {
        char *full = g_strdup_printf("%s %s", name, msg);
        line_cb(full, line_cb_data);
        g_free(full);
    }

    g_free(msg);
}

void uni_log_set_line_callback(UniLogLineFunc cb, gpointer user_data)
{
    g_mutex_lock(&log_mutex);
    line_cb = cb;
    line_cb_data = user_data;
    g_mutex_unlock(&log_mutex);
}

void uni_log_bytes(UniLogLevel level, const char *prefix,
                   const char *data, gsize len)
{
    /* Chunks can come from pipes without a NUL terminator. */
    char *buf = g_strndup(data, len);
    uni_log(level, "%s%s", prefix ? prefix : "", buf);
    g_free(buf);
}
