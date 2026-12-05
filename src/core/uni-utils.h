/*
 * Universal Linux Installer — misc utilities
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <glib.h>
#include <stdbool.h>
#include <sys/types.h>

/*
 * Run a command synchronously and capture its stdout.
 * Returns the full stdout text (caller frees), or NULL and sets error
 * when the exit status is non-zero. Stderr is logged.
 */
char *uni_run_capture(const char **argv, int *exit_status, GError **error);

/*
 * Run a command with live line-by-line streaming to the log.
 * Returns true when the process exited with status 0.
 */
bool uni_run_stream(const char **argv, const char *working_dir, GError **error);

/*
 * Build a NULL-terminated argv from a format string, splitting on spaces.
 * Quotes are honoured. Caller frees with g_strfreev().
 */
char **uni_argv_parse(const char *cmdline);

/* Human-readable size, e.g. "476.9 GiB". Caller frees. */
char *uni_format_size(guint64 bytes);

/* Read the first line of a file into a freshly allocated string. */
char *uni_read_first_line(const char *path);

/* True when the file exists and is a regular file. */
bool uni_file_exists(const char *path);

/* True when the given program is found in PATH. */
bool uni_program_exists(const char *prog);

/* Escape a string for safe use inside single quotes in a shell command. */
char *uni_shell_escape(const char *s);

/* Validate a username the way this installer allows it:
 * 1..32 chars, letters (both cases), digits, '-', '_', '.'.
 * Unlike Debian's adduser defaults we deliberately allow uppercase. */
bool uni_username_valid(const char *username, char **reason);

/* Validate a hostname (RFC 1123): 1..63 chars, no leading/trailing '-'. */
bool uni_hostname_valid(const char *hostname, char **reason);

/* Strength 0..4 of a password; 3+ is accepted. */
int  uni_password_strength(const char *pw);

/* Compare dot-separated versions numerically, e.g. kernel versions. */
int  uni_version_cmp(const char *a, const char *b);

/* Fetch a URL to a local path using libcurl or wget/curl fallback. */
bool uni_fetch_url(const char *url, const char *dest, GError **error);

/* Total memory in KiB (0 on failure). */
guint64 uni_total_memory_kib(void);

/* Whether we are running as root (uid 0). */
bool uni_am_root(void);
