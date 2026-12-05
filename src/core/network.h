/*
 * Universal Linux Installer — network / Wi-Fi management
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <glib.h>
#include <stdbool.h>

typedef enum {
    UNI_NET_DISCONNECTED = 0,
    UNI_NET_CONNECTED_WIRED,
    UNI_NET_CONNECTED_WIFI,
} UniNetState;

/* One visible Wi-Fi network. */
typedef struct {
    char    *ssid;
    int      strength;      /* 0..100 */
    bool     secured;       /* has WPA/WEP */
    bool     connected;
} UniWifiNetwork;

/* One physical/logical network interface. */
typedef struct {
    char    *name;          /* "wlp3s0" */
    char    *type;          /* "wifi", "ethernet", "loopback" */
    char    *driver;
    bool     up;
    bool     is_wifi;
} UniNetIface;

/* Scan results. */
typedef struct {
    UniWifiNetwork *networks;
    gsize           n;
} UniWifiScan;

/* ------------------------------------------------------------------ */
/* State                                                               */
/* ------------------------------------------------------------------ */

UniNetState  uni_net_state(void);

/* True when any route to the internet exists. */
bool         uni_net_online(void);

/* ------------------------------------------------------------------ */
/* Interfaces                                                          */
/* ------------------------------------------------------------------ */

/* Enumerate network interfaces (caller frees with uni_net_ifaces_free). */
UniNetIface *uni_net_ifaces(gsize *n);
void         uni_net_ifaces_free(UniNetIface *ifaces);

/* Wi-Fi capable interface to use, or NULL when none is up. */
char        *uni_net_pick_wifi_iface(void);

/* ------------------------------------------------------------------ */
/* Wi-Fi scanning and connection                                       */
/* ------------------------------------------------------------------ */

/* Scan for visible networks using nmcli (falls back to iwlist). */
UniWifiScan *uni_wifi_scan(const char *iface, GError **error);
void         uni_wifi_scan_free(UniWifiScan *scan);

/* Connect to a network. password may be NULL for open networks. */
bool         uni_wifi_connect(const char *iface, const char *ssid,
                              const char *password, GError **error);

/* Wait for any internet connectivity (used before package installs). */
bool         uni_net_wait_online(guint timeout_seconds);

/* Install-time helper: does this live system have the NM plugins we
 * need? Used to warn users *before* an install that Wi-Fi will work. */
bool         uni_net_plugins_present(void);
