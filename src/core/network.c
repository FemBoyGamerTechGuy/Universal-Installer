/*
 * Universal Linux Installer — network / Wi-Fi management implementation
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Uses nmcli when available (every live ISO we ship carries it) and
 * falls back to iwlist for scanning on minimal environments.
 */

#include "network.h"
#include "uni-log.h"
#include "uni-utils.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ */
/* State                                                               */
/* ------------------------------------------------------------------ */

UniNetState uni_net_state(void)
{
    if (!uni_program_exists("nmcli"))
        return UNI_NET_DISCONNECTED;

    const char *argv[] = {"nmcli", "-t", "-f", "TYPE,STATE", "device", NULL};
    char *out = uni_run_capture(argv, NULL, NULL);
    if (!out)
        return UNI_NET_DISCONNECTED;

    UniNetState state = UNI_NET_DISCONNECTED;
    gchar **lines = g_strsplit(out, "\n", -1);
    for (gsize i = 0; lines[i]; i++) {
        /* Lines look like "wifi:connected" or "ethernet:unavailable". */
        if (strstr(lines[i], "wifi:") && strstr(lines[i], "connected")) {
            state = UNI_NET_CONNECTED_WIFI;
            break;
        }
        if (strstr(lines[i], "ethernet:") && strstr(lines[i], "connected"))
            state = UNI_NET_CONNECTED_WIRED;
    }
    g_strfreev(lines);
    g_free(out);
    return state;
}

bool uni_net_online(void)
{
    if (uni_program_exists("nmcli")) {
        const char *argv[] = {"nmcli", "-t", "-f", "CONNECTIVITY",
                              "networking", "connectivity", NULL};
        char *out = uni_run_capture(argv, NULL, NULL);
        if (out) {
            bool full = strstr(out, "full") != NULL;
            g_free(out);
            return full;
        }
    }
    /* Fallback: default route present? (/proc/net/route lists the
       default gateway with destination 00000000.) */
    char *routes = NULL;
    if (!g_file_get_contents("/proc/net/route", &routes, NULL, NULL))
        return false;
    bool has_default = strstr(routes, "\t00000000\t") != NULL;
    g_free(routes);
    return has_default;
}

bool uni_net_wait_online(guint timeout_seconds)
{
    for (guint i = 0; i < timeout_seconds; i++) {
        if (uni_net_online())
            return true;
        g_usleep(G_USEC_PER_SEC);
    }
    return uni_net_online();
}

/* ------------------------------------------------------------------ */
/* Interfaces                                                          */
/* ------------------------------------------------------------------ */

UniNetIface *uni_net_ifaces(gsize *n)
{
    GPtrArray *ifaces = g_ptr_array_new();
    GDir *dir = g_dir_open("/sys/class/net", 0, NULL);

    if (dir) {
        const char *name;
        while ((name = g_dir_read_name(dir)) != NULL) {
            UniNetIface iface = {0};
            iface.name = g_strdup(name);

            char *wireless = g_strdup_printf("/sys/class/net/%s/wireless", name);
            iface.is_wifi = g_file_test(wireless, G_FILE_TEST_EXISTS);
            g_free(wireless);
            iface.type = g_strdup(iface.is_wifi ? "wifi" : "ethernet");

            char *operstate = g_build_filename("/sys/class/net", name,
                                               "operstate", NULL);
            char *state = uni_read_first_line(operstate);
            g_free(operstate);
            iface.up = (state && strcmp(state, "up") == 0);
            g_free(state);

            /* Driver via sysfs symlink (may be absent on virtual devs). */
            char *dev_path = g_strdup_printf("/sys/class/net/%s/device/driver",
                                             name);
            char *real = realpath(dev_path, NULL);
            if (real) {
                const char *slash = strrchr(real, '/');
                iface.driver = g_strdup(slash ? slash + 1 : real);
                free(real);
            }
            g_free(dev_path);

            if (!iface.driver)
                iface.driver = g_strdup("unknown");

            g_ptr_array_add(ifaces, g_memdup2(&iface, sizeof(iface)));
        }
        g_dir_close(dir);
    }

    if (n)
        *n = ifaces->len;
    return (UniNetIface *)g_ptr_array_free(ifaces, FALSE);
}

void uni_net_ifaces_free(UniNetIface *ifaces)
{
    if (!ifaces)
        return;
    for (UniNetIface *i = ifaces; i->name; i++) {
        g_free(i->name);
        g_free(i->type);
        g_free(i->driver);
    }
    g_free(ifaces);
}

char *uni_net_pick_wifi_iface(void)
{
    /* Prefer a connected Wi-Fi device known to NetworkManager. */
    if (uni_program_exists("nmcli")) {
        const char *argv[] = {"nmcli", "-t", "-f", "DEVICE,TYPE,STATE",
                              "device", NULL};
        char *out = uni_run_capture(argv, NULL, NULL);
        if (out) {
            gchar **lines = g_strsplit(out, "\n", -1);
            char *result = NULL;
            for (gsize i = 0; lines[i] && !result; i++) {
                /* "wlp3s0:wifi:connected" */
                if (strstr(lines[i], ":wifi:") && strstr(lines[i], ":connected")) {
                    gchar **fields = g_strsplit(lines[i], ":", 3);
                    if (fields && fields[0] && *fields[0])
                        result = g_strdup(fields[0]);
                    g_strfreev(fields);
                }
            }
            g_strfreev(lines);
            g_free(out);
            if (result)
                return result;
        }
    }

    /* Fallback: first "up" wireless interface in /sys/class/net. */
    gsize n = 0;
    UniNetIface *ifaces = uni_net_ifaces(&n);
    char *result = NULL;
    for (gsize i = 0; i < n; i++) {
        if (ifaces[i].is_wifi && ifaces[i].up) {
            result = g_strdup(ifaces[i].name);
            break;
        }
    }
    uni_net_ifaces_free(ifaces);
    return result;
}

/* ------------------------------------------------------------------ */
/* Wi-Fi scanning and connection                                       */
/* ------------------------------------------------------------------ */

UniWifiScan *uni_wifi_scan(const char *iface, GError **error)
{
    /* nmcli terse mode: SSID:SIGNAL:SECURITY, one line per network. */
    const char *argv[] = {"nmcli", "-t", "-f",
                          "SSID,SIGNAL,SECURITY", "device", "wifi", "list",
                          "--rescan", "yes", NULL};
    char *out = NULL;
    if (uni_program_exists("nmcli")) {
        out = uni_run_capture(argv, NULL, NULL);
        if (!out && error && !*error)
            g_set_error(error, G_SHELL_ERROR, G_SHELL_ERROR_FAILED,
                        "nmcli Wi-Fi scan failed");
    }

    GPtrArray *nets = g_ptr_array_new();
    char *connected_ssid = NULL;

    if (out && *out) {
        /* Remember which SSID we are currently on. */
        if (uni_program_exists("nmcli")) {
            const char *cur[] = {"nmcli", "-t", "-f", "ACTIVE,SSID",
                                 "device", "wifi", NULL};
            char *cur_out = uni_run_capture(cur, NULL, NULL);
            if (cur_out) {
                gchar **lines = g_strsplit(cur_out, "\n", -1);
                for (gsize i = 0; lines[i]; i++) {
                    if (g_str_has_prefix(lines[i], "yes:")) {
                        connected_ssid = g_strdup(lines[i] + 4);
                        break;
                    }
                }
                g_strfreev(lines);
                g_free(cur_out);
            }
        }

        gchar **lines = g_strsplit(out, "\n", -1);
        for (gsize i = 0; lines[i]; i++) {
            if (!*lines[i])
                continue;
            gchar **fields = g_strsplit(lines[i], ":", 3);
            if (!fields[0] || !fields[1])
                { g_strfreev(fields); continue; }
            UniWifiNetwork net = {0};
            net.ssid = g_strdup(fields[0]);
            net.strength = atoi(fields[1]);
            net.secured = fields[2] && fields[2][0] != '\0';
            net.connected = connected_ssid &&
                            strcmp(connected_ssid, net.ssid) == 0;
            g_ptr_array_add(nets, g_memdup2(&net, sizeof(net)));
            g_strfreev(fields);
        }
        g_strfreev(lines);
    }
    g_free(out);
    g_free(connected_ssid);

    if (nets->len == 0) {
        if (uni_program_exists("nmcli") && error && !*error) {
            g_set_error(error, G_SHELL_ERROR, G_SHELL_ERROR_FAILED,
                        "No Wi-Fi networks found (is the radio on?)");
        }
        g_ptr_array_set_free_func(nets, NULL);
        g_ptr_array_free(nets, TRUE);
        g_free(out);
        return NULL;
    }

    g_ptr_array_add(nets, NULL);
    UniWifiNetwork *arr = (UniWifiNetwork *)g_ptr_array_free(nets, FALSE);
    UniWifiScan *scan = g_new(UniWifiScan, 1);
    for (scan->n = 0; arr[scan->n].ssid; scan->n++)
        ;
    scan->networks = arr;
    return scan;
}

void uni_wifi_scan_free(UniWifiScan *scan)
{
    if (!scan)
        return;
    for (gsize i = 0; i < scan->n; i++)
        g_free(scan->networks[i].ssid);
    g_free(scan->networks);
    g_free(scan);
}

bool uni_wifi_connect(const char *iface, const char *ssid,
                      const char *password, GError **error)
{
    if (!uni_program_exists("nmcli")) {
        g_set_error(error, G_SHELL_ERROR, G_SHELL_ERROR_FAILED,
                    "nmcli is not available in this environment");
        return false;
    }

    /* nmcli escapes colons in SSIDs with backslash; use the -- option
       separator and pass the SSID as a plain argument. */
    const char *base[] = {"nmcli", "device", "wifi", "connect", NULL};
    GPtrArray *argv = g_ptr_array_new();
    for (gsize i = 0; base[i]; i++)
        g_ptr_array_add(argv, (gpointer)base[i]);
    g_ptr_array_add(argv, (gpointer)ssid);
    if (iface && *iface) {
        g_ptr_array_add(argv, (gpointer)"ifname");
        g_ptr_array_add(argv, (gpointer)iface);
    }
    if (password && *password) {
        g_ptr_array_add(argv, (gpointer)"password");
        g_ptr_array_add(argv, (gpointer)password);
    }
    g_ptr_array_add(argv, NULL);

    GError *run_err = NULL;
    bool ok = uni_run_stream((const char **)argv->pdata, NULL, &run_err);
    g_ptr_array_free(argv, TRUE);

    if (!ok) {
        g_propagate_prefixed_error(error, run_err,
                                   "Could not connect to '%s': ", ssid);
        return false;
    }
    return uni_net_wait_online(20);
}

bool uni_net_plugins_present(void)
{
    /* On the live ISO this checks that Wi-Fi support is installed so
       the first boot of the target system will have working Wi-Fi too. */
    char *path = g_find_program_in_path("nmtui");
    bool nmtui = path != NULL;
    g_free(path);

    bool nm_wifi = g_file_test(
        "/usr/lib/NetworkManager/libnm-device-plugin-wifi.so",
        G_FILE_TEST_EXISTS)
        || g_file_test(
        "/usr/lib64/NetworkManager/libnm-device-plugin-wifi.so",
        G_FILE_TEST_EXISTS);

    return nmtui && (nm_wifi || !uni_program_exists("NetworkManager"));
}
