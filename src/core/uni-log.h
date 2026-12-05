/*
 * Universal Linux Installer — logging
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <glib.h>
#include <stdio.h>

typedef enum {
    UNI_LOG_DEBUG = 0,
    UNI_LOG_INFO,
    UNI_LOG_WARN,
    UNI_LOG_ERROR,
} UniLogLevel;

void   uni_log_init(const char *log_file_path);
void   uni_log_close(void);
void   uni_log(UniLogLevel level, const char *fmt, ...) G_GNUC_PRINTF(2, 3);
void   uni_log_bytes(UniLogLevel level, const char *prefix,
                      const char *data, gsize len);
const char *uni_log_level_name(UniLogLevel level);

/* Raw line callback so the GUI can stream subprocess output live. */
typedef void (*UniLogLineFunc)(const char *line, gpointer user_data);
void uni_log_set_line_callback(UniLogLineFunc cb, gpointer user_data);

#define UNI_LOG_TRACE(fmt, ...) uni_log(UNI_LOG_DEBUG, "[%s:%d] " fmt, G_STRFUNC, __LINE__, ##__VA_ARGS__)
#define LOGD(fmt, ...) uni_log(UNI_LOG_DEBUG, fmt, ##__VA_ARGS__)
#define LOGI(fmt, ...) uni_log(UNI_LOG_INFO,  fmt, ##__VA_ARGS__)
#define LOGW(fmt, ...) uni_log(UNI_LOG_WARN,  fmt, ##__VA_ARGS__)
#define LOGE(fmt, ...) uni_log(UNI_LOG_ERROR, fmt, ##__VA_ARGS__)
