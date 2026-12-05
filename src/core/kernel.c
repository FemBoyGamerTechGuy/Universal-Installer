/*
 * Universal Linux Installer — kernel selection
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The user asked for "the binary release of the latest linux kernel".
 * We query kernel.org's JSON releases feed
 * (https://www.kernel.org/releases.json) which lists every published
 * mainline, stable and longterm version with its exact tarball path.
 * Distros that package mainline kernels directly (Arch) get the newest
 * distro package; Fedora/Debian get the distro kernel by default with
 * an option for the newest stable kernel.org release via our post
 * install hook (kernel builds from source are out of scope for the
 * installer, so on Fedora/Debian "latest binary" means the newest
 * binary kernel package their repos offer, which tracks kernel.org
 * stable closely).
 */

#include "packages.h"
#include "uni-log.h"
#include "uni-utils.h"

#include <string.h>

#include <glib/gstdio.h>

/* kernel.org releases.json entry we care about. */
typedef struct {
    bool   seen_latest;
    bool   seen_lts;
    char  *latest;
    char  *lts;
} KernelScan;

/*
 * The JSON looks like:
 * {"releases":[
 *   {"version":"6.18.2","moniker":"stable","source":...},
 *   {"version":"6.17","moniker":"mainline",...},
 *   {"version":"6.12.14","moniker":"longterm",...}, ...]}
 *
 * We scan for the first (highest) "stable", the "mainline", and the
 * highest "longterm".
 */
static void kernel_scan_buffer(const char *body, KernelScan *scan)
{
    const char *p = body;
    while ((p = strstr(p, "{\"version\"")) != NULL) {
        const char *entry = p;
        const char *v = strstr(entry, "\"version\":\"");
        const char *m = strstr(entry, "\"moniker\":\"");
        if (v && m && m > v) {
            v += strlen("\"version\":\"");
            const char *vend = strchr(v, '"');
            m += strlen("\"moniker\":\"");
            const char *mend = strchr(m, '"');
            if (vend && mend) {
                gsize vlen = (gsize)(vend - v);
                gsize mlen = (gsize)(mend - m);
                const char *moniker = m;
                if (mlen == strlen("stable") &&
                    strncmp(moniker, "stable", mlen) == 0 && !scan->seen_latest) {
                    scan->latest = g_strndup(v, vlen);
                    scan->seen_latest = true;
                } else if (mlen == strlen("longterm") &&
                           strncmp(moniker, "longterm", mlen) == 0 && !scan->seen_lts) {
                    scan->lts = g_strndup(v, vlen);
                    scan->seen_lts = true;
                }
            }
        }
        p += strlen("{\"version\"");
    }
}

bool uni_kernel_query_latest(char **latest, char **lts, GError **error)
{
    char *tmp = g_build_filename(g_get_tmp_dir(), "uni-kernel-org.json", NULL);
    if (!uni_fetch_url("https://www.kernel.org/releases.json", tmp, error)) {
        g_free(tmp);
        return false;
    }
    gchar *body = NULL;
    if (!g_file_get_contents(tmp, &body, NULL, NULL)) {
        g_free(tmp);
        g_set_error(error, G_SHELL_ERROR, G_SHELL_ERROR_FAILED,
                    "Could not read kernel.org release data");
        return false;
    }
    g_unlink(tmp);
    g_free(tmp);

    KernelScan scan = {0};
    kernel_scan_buffer(body, &scan);
    g_free(body);

    if (!scan.latest && !scan.lts) {
        g_set_error(error, G_SHELL_ERROR, G_SHELL_ERROR_FAILED,
                    "Could not parse kernel.org releases");
        return false;
    }
    if (latest) *latest = scan.latest; else g_free(scan.latest);
    if (lts)    *lts = scan.lts;      else g_free(scan.lts);
    return true;
}
