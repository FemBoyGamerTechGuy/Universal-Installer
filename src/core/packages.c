/*
 * Universal Linux Installer — package & driver catalog implementation
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "packages.h"
#include "uni-log.h"
#include "uni-utils.h"

#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ */
/* Base package sets                                                   */
/* ------------------------------------------------------------------ */

/*
 * Fedora minimal-but-usable base. @core is Anaconda's minimal group;
 * @standard gives a usable system. We explicitly add the NetworkManager
 * plugins right here so a "minimal" install still gets real WiFi:
 *   NetworkManager-wifi        – Wi-Fi device support
 *   NetworkManager-bluetooth   – tethering/PAN over Bluetooth
 *   NetworkManager-tui         – nmtui, terminal Wi-Fi manager
 * (These are the real Fedora repo package names.)
 */
static const char *const fedora_base[] = {
    "@core", "@standard",
    "NetworkManager", "NetworkManager-wifi",
    "NetworkManager-bluetooth", "NetworkManager-tui",
    "bash-completion", "bzip2", "curl", "git-core",
    "less", "man-db", "nano-default-editor", "openssh-clients",
    "openssh-server", "sudo", "tar", "unzip", "wget", "which",
    NULL
};

static const char *const debian_base[] = {
    /* debootstrap --variant=minbase plus these via apt in the chroot. */
    "locales", "sudo", "bash-completion", "bzip2", "curl", "git",
    "less", "man-db", "nano", "openssh-client", "openssh-server",
    "tar", "unzip", "wget", "xz-utils", "network-manager",
    "network-manager-gnome", /* brings nmtui too */
    NULL
};

static const char *const arch_base[] = {
    "base", "linux", "linux-firmware", "networkmanager",
    "nm-connection-editor", "sudo", "bash-completion", "curl", "git",
    "less", "man-db", "nano", "openssh", "tar", "unzip", "wget",
    "which", "xz",
    NULL
};

const char *const *uni_packages_base(UniDistroId distro)
{
    switch (distro) {
    case UNI_DISTRO_FEDORA: return fedora_base;
    case UNI_DISTRO_DEBIAN: return debian_base;
    case UNI_DISTRO_ARCH:   return arch_base;
    default:                return fedora_base;
    }
}

/* Extra network packages per distro. The NM plugins above are folded
 * into the Fedora base set; here we add distro-specific extras. */
static const char *const fedora_network[] = {
    "NetworkManager-wifi", "NetworkManager-bluetooth", "NetworkManager-tui",
    "iwd", /* alternative Wi-Fi daemon, useful for debugging */
    "wireless-regdb", "crda",
    NULL
};

static const char *const debian_network[] = {
    "network-manager", "wpasupplicant", "wireless-regdb",
    "bluez", "pulseaudio-module-bluetooth",
    NULL
};

static const char *const arch_network[] = {
    "networkmanager", "wpa_supplicant", "iwd", "wireless-regdb",
    "bluez", "bluez-utils",
    NULL
};

const char *const *uni_packages_network(UniDistroId distro)
{
    switch (distro) {
    case UNI_DISTRO_FEDORA: return fedora_network;
    case UNI_DISTRO_DEBIAN: return debian_network;
    case UNI_DISTRO_ARCH:   return arch_network;
    default:                return fedora_network;
    }
}

/* X11 desktop stack. We default to Xfce: light, classic X11, works on
 * the oldest hardware including 340xx-era NVIDIA GPUs. */
static const char *const fedora_desktop[] = {
    "@base-x", "@xfce-desktop", "lightdm",
    "gtk4", "libadwaita", "adwaita-icon-theme",
    "gvfs", "xdg-user-dirs", "xdg-utils", "xterm",
    "thunar-archive-plugin", "mousepad",
    NULL
};

static const char *const debian_desktop[] = {
    "xfce4", "xfce4-goodies", "lightdm", "xorg",
    "gtk4", "libadwaita-1-0", "adwaita-icon-theme",
    "gvfs", "xdg-user-dirs", "xdg-utils", "xterm",
    NULL
};

static const char *const arch_desktop[] = {
    "xfce4", "xfce4-goodies", "lightdm", "xorg-server",
    "gtk4", "libadwaita", "adwaita-icon-theme",
    "gvfs", "xdg-user-dirs", "xdg-utils", "xterm",
    NULL
};

const char *const *uni_packages_desktop(UniDistroId distro)
{
    switch (distro) {
    case UNI_DISTRO_FEDORA: return fedora_desktop;
    case UNI_DISTRO_DEBIAN: return debian_desktop;
    case UNI_DISTRO_ARCH:   return arch_desktop;
    default:                return fedora_desktop;
    }
}

/* Boot + filesystem + firmware. */
static const char *const fedora_boot[] = {
    "grub2-efi-x64", "shim-x64", "efibootmgr", "grub2-tools",
    "dosfstools", "e2fsprogs", "xfsprogs", "btrfs-progs",
    "linux-firmware", "linux-firmware-whql",
    "intel-media-driver", "microcode_ctl",
    NULL
};

static const char *const debian_boot[] = {
    "grub-efi-amd64", "grub-efi-amd64-bin", "grub2-common",
    "efibootmgr", "dosfstools", "e2fsprogs", "btrfs-progs",
    "firmware-linux", "firmware-linux-nonfree",
    "intel-microcode", "amd64-microcode",
    NULL
};

static const char *const arch_boot[] = {
    "grub", "efibootmgr", "efitools", "dosfstools", "e2fsprogs",
    "btrfs-progs", "linux-firmware", "intel-ucode", "amd-ucode",
    NULL
};

const char *const *uni_packages_boot(UniDistroId distro)
{
    switch (distro) {
    case UNI_DISTRO_FEDORA: return fedora_boot;
    case UNI_DISTRO_DEBIAN: return debian_boot;
    case UNI_DISTRO_ARCH:   return arch_boot;
    default:                return fedora_boot;
    }
}

/* ------------------------------------------------------------------ */
/* Driver catalog                                                      */
/* ------------------------------------------------------------------ */

#define NV_DESC_NEW  "Latest proprietary driver for GeForce RTX / GTX and Quadro"
#define NV_DESC_390  "Legacy driver for Kepler GPUs (GTX 600/700 series)"
#define NV_DESC_340  "Very-legacy driver for GeForce 8/9/100–400 series"

static UniDriverEntry catalog[] = {
    /* ---- GPU ---- */
    { UNI_DRV_GPU_OPEN, "gpu-open", "Open graphics (Mesa)",
      "Free drivers for Intel, AMD and NVIDIA (Nouveau/NVK) — works everywhere",
      "Mesa", true, false },

    { UNI_DRV_NVIDIA, "nvidia-latest", "NVIDIA (latest)",
      NV_DESC_NEW, "NVIDIA", false, false },

    { UNI_DRV_NVIDIA_LEGACY, "nvidia-390xx", "NVIDIA 390xx legacy",
      NV_DESC_390, "NVIDIA", false, false },

    { UNI_DRV_NVIDIA_340, "nvidia-340", "NVIDIA 340xx legacy",
      NV_DESC_340, "NVIDIA", false, false },

    { UNI_DRV_AMD_VULKAN, "amd-vulkan", "AMD Vulkan extras",
      "RADV is included with Mesa; adds amdvlk and OpenCL compute",
      "AMD", false, false },

    /* ---- Wi-Fi (the out-of-the-box section) ---- */
    { UNI_DRV_WIFI_INTEL, "wifi-intel", "Intel Wi-Fi firmware",
      "Firmware for Intel Centrino / Wireless-AC / Wi-Fi 6/6E/7 cards",
      "Intel", true, false },

    { UNI_DRV_WIFI_REALTEK, "wifi-realtek", "Realtek Wi-Fi firmware",
      "RTL8xxx, 8821/8822 series dongles and PCIe cards",
      "Realtek", true, false },

    { UNI_DRV_WIFI_BROADCOM, "wifi-broadcom", "Broadcom Wi-Fi",
      "BCM43xx full MAC + brcmfmac SDIO/USB firmware (most Macs)",
      "Broadcom", true, false },

    { UNI_DRV_WIFI_MEDIATEK, "wifi-mediatek", "MediaTek Wi-Fi firmware",
      "MT79xx Wi-Fi 6/6E cards found in modern laptops",
      "MediaTek", true, false },

    { UNI_DRV_WIFI_ATHEROS, "wifi-atheros", "Atheros Wi-Fi",
      "ath5k/ath9k/ath10k firmware (older laptops, ThinkPads)",
      "Qualcomm Atheros", true, false },

    { UNI_DRV_WIFI_ALL_FIRMWARE, "wifi-all", "All Wi-Fi firmware",
      "linux-firmware complete — guarantees any card works, larger download",
      "All vendors", false, false },

    /* ---- Bluetooth ---- */
    { UNI_DRV_BT_STACK, "bluetooth", "Bluetooth stack",
      "BlueZ + NetworkManager-bluetooth + PulseAudio/PipeWire BT audio",
      "Generic", true, false },

    /* ---- Tools ---- */
    { UNI_DRV_NM_TOOLS, "nm-tools", "NetworkManager tools (recommended)",
      "nmtui terminal Wi-Fi manager + nm-connection-editor GUI",
      "Generic", true, false },
};

UniDriverEntry *uni_drivers_catalog(gsize *n)
{
    if (n) *n = G_N_ELEMENTS(catalog);
    /* Hand out a copy so the GUI can toggle .selected freely. */
    UniDriverEntry *copy = g_memdup2(catalog, sizeof(catalog));
    return copy;
}

void uni_drivers_free(UniDriverEntry *entries)
{
    g_free(entries);
}

char **uni_driver_packages(UniDriverKind kind, UniDistroId distro)
{
    GPtrArray *pkgs = g_ptr_array_new_with_free_func(g_free);

#define ADD(...) do { \
        const char *_p[] = {__VA_ARGS__, NULL}; \
        for (gsize _i = 0; _p[_i]; _i++) g_ptr_array_add(pkgs, g_strdup(_p[_i])); \
    } while (0)

    /* On Fedora all of these names exist in the official repos / RPM
       Fusion. On Debian/Arch we map to their equivalents below. */
    switch (kind) {
    case UNI_DRV_GPU_OPEN:
        if (distro == UNI_DISTRO_FEDORA)
            ADD("mesa-dri-drivers", "mesa-vulkan-drivers", "vulkan-tools",
                "glx-utils", "mesa-libGL");
        else if (distro == UNI_DISTRO_DEBIAN)
            ADD("mesa-utils", "mesa-vulkan-drivers", "vulkan-tools");
        else
            ADD("mesa", "vulkan-radeon", "vulkan-intel", "vulkan-tools");
        break;

    case UNI_DRV_NVIDIA:
        if (distro == UNI_DISTRO_FEDORA)
            ADD("akmod-nvidia", "xorg-x11-drv-nvidia-cuda");
        else if (distro == UNI_DISTRO_DEBIAN)
            ADD("nvidia-driver", "nvidia-smi", "nvidia-settings");
        else
            ADD("nvidia", "nvidia-utils", "nvidia-settings");
        break;

    case UNI_DRV_NVIDIA_LEGACY:
        if (distro == UNI_DISTRO_FEDORA)
            ADD("akmod-nvidia-390xx");
        else if (distro == UNI_DISTRO_DEBIAN)
            ADD("nvidia-legacy-390xx-driver");
        else
            ADD("nvidia-390xx", "nvidia-390xx-utils");
        break;

    case UNI_DRV_NVIDIA_340:
        if (distro == UNI_DISTRO_FEDORA)
            ADD("akmod-nvidia-340xx");
        else if (distro == UNI_DISTRO_DEBIAN)
            ADD("nvidia-legacy-340xx-driver");
        else
            ADD("nvidia-340xx", "nvidia-340xx-utils");
        break;

    case UNI_DRV_AMD_VULKAN:
        if (distro == UNI_DISTRO_FEDORA)
            ADD("amdvlk", "rocm-opencl", "clinfo");
        else if (distro == UNI_DISTRO_DEBIAN)
            ADD("amdvlk", "clinfo");
        else
            ADD("amdvlk", "rocm-opencl-runtime", "clinfo");
        break;

    case UNI_DRV_WIFI_INTEL:
        /* linux-firmware carries iwlwifi-*.ucode; the -extra subpackage
           on Fedora holds the rarer ones. */
        if (distro == UNI_DISTRO_FEDORA)
            ADD("NetworkManager-wifi", "NetworkManager-bluetooth",
                "NetworkManager-tui", "iwl7700-firmware", "iwlax2xx-firmware",
                "linux-firmware-iwlwifi");
        else if (distro == UNI_DISTRO_DEBIAN)
            ADD("firmware-iwlwifi", "firmware-misc-nonfree");
        else
            ADD("linux-firmware", "linux-firmware-network");
        break;

    case UNI_DRV_WIFI_REALTEK:
        if (distro == UNI_DISTRO_FEDORA)
            ADD("NetworkManager-wifi", "NetworkManager-tui",
                "rtl-sdr-firmware",
                "linux-firmware");
        else if (distro == UNI_DISTRO_DEBIAN)
            ADD("firmware-realtek", "firmware-misc-nonfree");
        else
            ADD("linux-firmware", "rtl8821cu-dkms", "rtl8821ce-dkms");
        break;

    case UNI_DRV_WIFI_BROADCOM:
        if (distro == UNI_DISTRO_FEDORA)
            ADD("NetworkManager-wifi", "NetworkManager-tui",
                "broadcom-sta", "brcmfmac-firmware");
        else if (distro == UNI_DISTRO_DEBIAN)
            ADD("firmware-brcm80211", "broadcom-sta-dkms",
                "firmware-misc-nonfree");
        else
            ADD("broadcom-wl", "brcmfmac-firmware");
        break;

    case UNI_DRV_WIFI_MEDIATEK:
        if (distro == UNI_DISTRO_FEDORA)
            ADD("NetworkManager-wifi", "NetworkManager-tui",
                "mt7xxx-firmware", "linux-firmware");
        else if (distro == UNI_DISTRO_DEBIAN)
            ADD("firmware-mediatek", "firmware-misc-nonfree");
        else
            ADD("linux-firmware", "mt7921e-firmware");
        break;

    case UNI_DRV_WIFI_ATHEROS:
        if (distro == UNI_DISTRO_FEDORA)
            ADD("NetworkManager-wifi", "NetworkManager-tui",
                "atheros-firmware", "linux-firmware");
        else if (distro == UNI_DISTRO_DEBIAN)
            ADD("firmware-atheros", "firmware-misc-nonfree");
        else
            ADD("linux-firmware", "ath9k-htc-firmware", "ath10k-firmware");
        break;

    case UNI_DRV_WIFI_ALL_FIRMWARE:
        if (distro == UNI_DISTRO_FEDORA)
            ADD("NetworkManager-wifi", "NetworkManager-bluetooth",
                "NetworkManager-tui", "linux-firmware", "linux-firmware-extra",
                "linux-firmware-whql");
        else if (distro == UNI_DISTRO_DEBIAN)
            ADD("firmware-linux", "firmware-linux-nonfree",
                "firmware-misc-nonfree", "firmware-iwlwifi", "firmware-realtek",
                "firmware-brcm80211", "firmware-atheros", "firmware-mediatek");
        else
            ADD("linux-firmware", "linux-firmware-network");
        break;

    case UNI_DRV_BT_STACK:
        if (distro == UNI_DISTRO_FEDORA)
            ADD("NetworkManager-bluetooth", "bluez", "bluez-cups",
                "bluez-hid2hci", "bluez-libs", "bluez-tools",
                "pipewire-audio", "pipewire-alsa");
        else if (distro == UNI_DISTRO_DEBIAN)
            ADD("bluez", "bluez-tools", "bluez-obexd", "pulseaudio-module-bluetooth");
        else
            ADD("bluez", "bluez-utils", "bluez-obex", "pipewire-pulse");
        break;

    case UNI_DRV_NM_TOOLS:
        if (distro == UNI_DISTRO_FEDORA)
            ADD("NetworkManager-tui", "NetworkManager-wifi",
                "network-manager-applet");
        else if (distro == UNI_DISTRO_DEBIAN)
            ADD("network-manager-gnome", "nmtui");
        else
            ADD("network-manager-applet", "nm-connection-editor");
        break;

    default:
        break;
    }

#undef ADD

    g_ptr_array_add(pkgs, NULL);
    return (char **)g_ptr_array_free(pkgs, FALSE);
}

const char *uni_driver_note(UniDriverKind kind)
{
    switch (kind) {
    case UNI_DRV_NVIDIA:         return "Requires RPM Fusion (added automatically).";
    case UNI_DRV_NVIDIA_LEGACY:  return "Kepler GPUs · RPM Fusion · nouveau blacklisted.";
    case UNI_DRV_NVIDIA_340:     return "GeForce 8–400 series · RPM Fusion · nouveau blacklisted.";
    case UNI_DRV_GPU_OPEN:       return "Recommended default for most hardware.";
    case UNI_DRV_AMD_VULKAN:     return "RADV already ships with Mesa; this adds AMDVLK + OpenCL.";
    case UNI_DRV_WIFI_INTEL:     return "Installs iwlwifi firmware + NetworkManager-wifi.";
    case UNI_DRV_WIFI_REALTEK:   return "Installs Realtek firmware + NetworkManager-wifi.";
    case UNI_DRV_WIFI_BROADCOM:  return "brcmfmac/broadcom-sta + NetworkManager-wifi.";
    case UNI_DRV_WIFI_MEDIATEK:  return "MT79xx firmware + NetworkManager-wifi.";
    case UNI_DRV_WIFI_ATHEROS:   return "ath* firmware + NetworkManager-wifi.";
    case UNI_DRV_WIFI_ALL_FIRMWARE: return "Largest download, zero surprises.";
    case UNI_DRV_BT_STACK:       return "Adds NetworkManager-bluetooth + BlueZ.";
    case UNI_DRV_NM_TOOLS:       return "nmtui for terminal Wi-Fi management.";
    default:                     return "";
    }
}
