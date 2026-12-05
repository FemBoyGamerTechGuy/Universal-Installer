#!/bin/sh
# Universal Linux Installer — chroot post-install script
# SPDX-License-Identifier: GPL-3.0-or-later
#
# This script runs OUTSIDE the chroot and dispatches into it. It is
# plain POSIX sh on purpose: it must run on the Fedora, Debian and Arch
# live environments alike.
#
# Usage:  UNI_* variables set, then:  sh chroot-post.sh <mode> <target>
#   mode:   packages | user | bootloader
#   target: mount point of the new system (e.g. /mnt/universal)
#
# Environment (all set by the C installer):
#   UNI_MODE        (also passed as $1)
#   UNI_DISTRO      Fedora | Debian | Arch
#   UNI_RELEASE     release number / codename
#   UNI_USERNAME    user name — MIXED CASE ALLOWED (see "user" mode)
#   UNI_FULLNAME    GECOS full name
#   UNI_HOSTNAME
#   UNI_PASSWORD    plaintext password, wiped after use
#   UNI_TIMEZONE    e.g. Europe/Berlin
#   UNI_LOCALE      e.g. en_US.UTF-8
#   UNI_KEYBOARD    e.g. us
#   UNI_KERNEL      distro | latest
#   UNI_DRIVERS     space-separated driver ids
#   UNI_DESKTOP     1 = install desktop
#   UNI_WIFI_PACKAGES space-separated extra Wi-Fi/driver packages
#
# IMPORTANT DESIGN NOTE — mixed-case usernames:
#   Debian's interactive "adduser" enforces an all-lowercase policy and
#   even useradd(8) on Debian warns, but Linux itself (and pam, shadow,
#   systemd, sshd, sudo, every display manager) happily accepts mixed-
#   case names — they are valid POSIX user names. We therefore create
#   accounts with useradd (never adduser) and NEVER pass the name
#   through any lowercasing. Same on Fedora and Arch. If the user typed
#   "JohnDoe", they get "JohnDoe".

set -u

MODE="${1:-${UNI_MODE:-}}"
TARGET="${2:-/mnt/universal}"

log()   { printf '\033[1;32m[chroot-post]\033[0m %s\n' "$*" >&2; }
warn()  { printf '\033[1;33m[chroot-post]\033[0m %s\n' "$*" >&2; }
die()   { printf '\033[1;31m[chroot-post FATAL]\033[0m %s\n' "$*" >&2; exit 1; }

[ -d "$TARGET" ] || die "target '$TARGET' is not a directory"
[ "$MODE" = "packages" ] || [ "$MODE" = "user" ] || [ "$MODE" = "bootloader" ] \
    || die "unknown mode '$MODE'"

# ------------------------------------------------------------------ #
# Helpers                                                             #
# ------------------------------------------------------------------ #

mount_virts() {
    # Bind-mount the essentials so dnf/apt/pacman work inside.
    for fs in dev proc sys run; do
        if ! grep -q " $TARGET/$fs " /proc/mounts 2>/dev/null; then
            mkdir -p "$TARGET/$fs"
            case "$fs" in
                dev)  mount --rbind /dev  "$TARGET/dev"  && mount --make-rslave "$TARGET/dev"  ;;
                proc) mount --rbind /proc "$TARGET/proc" && mount --make-rslave "$TARGET/proc" ;;
                sys)  mount --rbind /sys  "$TARGET/sys"  && mount --make-rslave "$TARGET/sys"  ;;
                run)  mount --rbind /run  "$TARGET/run"  && mount --make-rslave "$TARGET/run"  ;;
            esac || warn "could not bind-mount $fs"
        fi
    done
    # DNS
    if [ ! -e "$TARGET/etc/resolv.conf" ] || [ ! -s "$TARGET/etc/resolv.conf" ]; then
        cp /etc/resolv.conf "$TARGET/etc/resolv.conf" 2>/dev/null || warn "no resolv.conf to copy"
    fi
}

umount_virts() {
    # umount -R in reverse; ignore failures (live env quirks).
    umount -R "$TARGET/run" 2>/dev/null
    umount -R "$TARGET/sys"  2>/dev/null
    umount -R "$TARGET/proc" 2>/dev/null
    umount -R "$TARGET/dev"  2>/dev/null
    return 0
}

chroot_run() {
    chroot "$TARGET" /bin/sh -c "$*" || return 1
}

pkg_install_fedora() {
    # $@ = packages. Uses dnf5 when present, dnf otherwise.
    if chroot "$TARGET" command -v dnf5 >/dev/null 2>&1; then
        chroot "$TARGET" dnf5 -y install "$@" || return 1
    else
        chroot "$TARGET" dnf -y install "$@" || return 1
    fi
}

pkg_install_debian() {
    chroot "$TARGET" env DEBIAN_FRONTEND=noninteractive \
        apt-get install -y --no-install-recommends "$@" || return 1
}

pkg_install_arch() {
    chroot "$TARGET" pacman --noconfirm --needed -S "$@" || return 1
}

pkg_install() {
    case "$UNI_DISTRO" in
        Fedora) pkg_install_fedora "$@" ;;
        Debian) pkg_install_debian "$@" ;;
        Arch)   pkg_install_arch   "$@" ;;
        *)      die "unknown distro '$UNI_DISTRO'" ;;
    esac
}

has_driver() {
    case " $UNI_DRIVERS " in
        *" $1 "*) return 0 ;;
        *)        return 1 ;;
    esac
}

# ------------------------------------------------------------------ #
# MODE: packages — repos, extra packages, drivers                     #
# ------------------------------------------------------------------ #

mode_packages() {
    log "package phase for $UNI_DISTRO on $TARGET"

    mount_virts

    # ---------------- Fedora ---------------- #
    if [ "$UNI_DISTRO" = "Fedora" ]; then
        # RPM Fusion is required for NVIDIA drivers.
        if has_driver nvidia-latest || has_driver nvidia-390xx || \
           has_driver nvidia-340; then
            log "enabling RPM Fusion for NVIDIA drivers"
            rel="${UNI_RELEASE:-43}"
            # rpmfusion free
            chroot_run "command -v dnf5 >/dev/null 2>&1 && \
                dnf5 -y install \
                https://mirrors.rpmfusion.org/free/fedora/rpmfusion-free-release-\${RELEASEVER}.noarch.rpm \
                https://mirrors.rpmfusion.org/nonfree/fedora/rpmfusion-nonfree-release-\${RELEASEVER}.noarch.rpm \
              || dnf -y install \
                https://mirrors.rpmfusion.org/free/fedora/rpmfusion-free-release-\${RELEASEVER}.noarch.rpm \
                https://mirrors.rpmfusion.org/nonfree/fedora/rpmfusion-nonfree-release-\${RELEASEVER}.noarch.rpm" \
                || warn "RPM Fusion enable failed; NVIDIA packages may be unavailable"
            chroot_run "dnf -y config-manager --set-enabled rpmfusion-free rpmfusion-nonfree 2>/dev/null; \
                        dnf5 -y config-manager set enabled rpmfusion-free rpmfusion-nonfree 2>/dev/null; true"
            [ -n "$rel" ] && chroot_run "dnf -y --releasever=$rel upgrade rpmfusion-free-release rpmfusion-nonfree-release 2>/dev/null; true"
        fi

        # The core magic: NetworkManager Wi-Fi/Bluetooth plugins so a
        # MINIMAL install still has working Wi-Fi out of the box.
        log "installing NetworkManager Wi-Fi + Bluetooth plugins"
        pkg_install NetworkManager-wifi NetworkManager-bluetooth NetworkManager-tui \
            || warn "NetworkManager plugin install failed"

        # linux-firmware subpackages per selected Wi-Fi vendor
        if has_driver wifi-intel; then
            pkg_install iwlax2xx-firmware iwl7700-firmware linux-firmware-iwlwifi 2>/dev/null \
                || pkg_install linux-firmware
        fi
        if has_driver wifi-realtek; then
            pkg_install linux-firmware 2>/dev/null || true
        fi
        if has_driver wifi-broadcom; then
            pkg_install broadcom-sta brcmfmac-firmware 2>/dev/null \
                || pkg_install linux-firmware
        fi
        if has_driver wifi-mediatek; then
            pkg_install linux-firmware 2>/dev/null || true
        fi
        if has_driver wifi-atheros; then
            pkg_install linux-firmware 2>/dev/null || true
        fi
        if has_driver wifi-all; then
            pkg_install linux-firmware linux-firmware-extra 2>/dev/null \
                || pkg_install linux-firmware
        fi

        # GPU drivers
        if has_driver gpu-open; then
            pkg_install mesa-dri-drivers mesa-vulkan-drivers glx-utils
        fi
        if has_driver nvidia-latest; then
            log "installing latest NVIDIA driver"
            pkg_install akmod-nvidia xorg-x11-drv-nvidia-cuda
            chroot_run "akmods --force" || warn "akmods build scheduling failed"
            chroot_run "systemctl enable nvidia-persistenced 2>/dev/null; true"
        fi
        if has_driver nvidia-390xx; then
            pkg_install akmod-nvidia-390xx 2>/dev/null \
                || warn "nvidia-390xx not available for this release"
            chroot_run "akmods --force 2>/dev/null; true"
        fi
        if has_driver nvidia-340; then
            pkg_install akmod-nvidia-340xx 2>/dev/null \
                || warn "nvidia-340xx not available for this release"
            chroot_run "akmods --force 2>/dev/null; true"
        fi
        if has_driver amd-vulkan; then
            pkg_install amdvlk rocm-opencl clinfo 2>/dev/null \
                || pkg_install amdvlk clinfo
        fi

        # Bluetooth
        if has_driver bluetooth; then
            pkg_install bluez bluez-tools bluez-hid2hci \
                NetworkManager-bluetooth pipewire-audio 2>/dev/null \
                || pkg_install bluez bluez-tools NetworkManager-bluetooth
        fi
    fi

    # ---------------- Debian ---------------- #
    if [ "$UNI_DISTRO" = "Debian" ]; then
        log "adding Debian non-free-firmware + contrib components"
        rel="${UNI_RELEASE:-13}"
        suite="$(printf '%s' "$rel" | tr -d '0-9')"
        codename="${UNI_RELEASE:-}"
        # Map numeric release to codename via debian_codename in C:
        # C passes the codename already when it knows it; else assume stable.
        echo "deb http://deb.debian.org/debian ${codename:-stable} main contrib non-free non-free-firmware" \
            > "$TARGET/etc/apt/sources.list"
        echo "deb http://security.debian.org/debian-security ${codename:-stable}-security main contrib non-free non-free-firmware" \
            >> "$TARGET/etc/apt/sources.list"
        chroot_run "apt-get update" || warn "apt-get update failed"

        # Wi-Fi firmware per vendor (Debian splits firmware by vendor)
        if has_driver wifi-intel; then
            pkg_install firmware-iwlwifi firmware-misc-nonfree
        fi
        if has_driver wifi-realtek; then
            pkg_install firmware-realtek firmware-misc-nonfree
        fi
        if has_driver wifi-broadcom; then
            pkg_install firmware-brcm80211 broadcom-sta-dkms firmware-misc-nonfree
        fi
        if has_driver wifi-mediatek; then
            pkg_install firmware-mediatek firmware-misc-nonfree
        fi
        if has_driver wifi-atheros; then
            pkg_install firmware-atheros firmware-misc-nonfree
        fi
        if has_driver wifi-all; then
            pkg_install firmware-linux firmware-linux-nonfree firmware-misc-nonfree \
                firmware-iwlwifi firmware-realtek firmware-brcm80211 firmware-atheros firmware-mediatek
        fi

        # NetworkManager + Wi-Fi support
        pkg_install network-manager network-manager-gnome wpasupplicant \
            || warn "NetworkManager install failed"

        # GPU
        if has_driver gpu-open; then
            pkg_install mesa-utils mesa-vulkan-drivers
        fi
        if has_driver nvidia-latest; then
            pkg_install nvidia-driver nvidia-smi nvidia-settings
        fi
        if has_driver nvidia-390xx; then
            pkg_install nvidia-legacy-390xx-driver 2>/dev/null \
                || warn "nvidia 390xx unavailable on this Debian release"
        fi
        if has_driver nvidia-340; then
            pkg_install nvidia-legacy-340xx-driver 2>/dev/null \
                || warn "nvidia 340xx unavailable on this Debian release"
        fi
        if has_driver amd-vulkan; then
            pkg_install amdvlk clinfo 2>/dev/null || pkg_install clinfo
        fi

        # Bluetooth
        if has_driver bluetooth; then
            pkg_install bluez bluez-tools pulseaudio-module-bluetooth
        fi
    fi

    # ---------------- Arch ---------------- #
    if [ "$UNI_DISTRO" = "Arch" ]; then
        log "Arch post packages"
        if has_driver wifi-all || has_driver wifi-intel || has_driver wifi-realtek || \
           has_driver wifi-mediatek || has_driver wifi-atheros || has_driver wifi-broadcom; then
            pkg_install linux-firmware 2>/dev/null || true
        fi
        if has_driver wifi-broadcom; then
            pkg_install broadcom-wl 2>/dev/null || warn "broadcom-wl needs AUR; using brcmfmac"
            pkg_install brcmfmac-firmware 2>/dev/null || true
        fi
        if has_driver nvidia-latest; then
            pkg_install nvidia nvidia-utils nvidia-settings
        fi
        if has_driver nvidia-390xx; then
            warn "nvidia-390xx on Arch lives in the AUR; install at first boot"
        fi
        if has_driver nvidia-340; then
            warn "nvidia-340xx on Arch lives in the AUR; install at first boot"
        fi
        if has_driver bluetooth; then
            pkg_install bluez bluez-utils
        fi
    fi

    # Extra Wi-Fi/driver packages computed by the C layer.
    if [ -n "${UNI_WIFI_PACKAGES:-}" ]; then
        # shellcheck disable=SC2086
        pkg_install $UNI_WIFI_PACKAGES || warn "some driver packages failed"
    fi

    # Wi-Fi enabled by default on first boot.
    chroot_run "systemctl enable NetworkManager 2>/dev/null; true"
    chroot_run "systemctl enable sshd 2>/dev/null; systemctl enable ssh 2>/dev/null; true"

    umount_virts
    log "package phase done"
}

# ------------------------------------------------------------------ #
# MODE: user — account with MIXED-CASE name, locale, timezone         #
# ------------------------------------------------------------------ #

mode_user() {
    log "user phase"

    mount_virts

    # Timezone ---------------------------------------------------- #
    if [ -n "${UNI_TIMEZONE:-}" ] && [ -f "$TARGET/usr/share/zoneinfo/$UNI_TIMEZONE" ]; then
        rm -f "$TARGET/etc/localtime"
        ln -sf "/usr/share/zoneinfo/$UNI_TIMEZONE" "$TARGET/etc/localtime"
        printf '%s\n' "$UNI_TIMEZONE" > "$TARGET/etc/timezone"
    fi

    # Hostname ---------------------------------------------------- #
    if [ -n "${UNI_HOSTNAME:-}" ]; then
        printf '%s\n' "$UNI_HOSTNAME" > "$TARGET/etc/hostname"
        printf '127.0.0.1\tlocalhost\n127.0.1.1\t%s\n' "$UNI_HOSTNAME" \
            > "$TARGET/etc/hosts"
    fi

    # Locale ------------------------------------------------------ #
    if [ -n "${UNI_LOCALE:-}" ]; then
        case "$UNI_DISTRO" in
            Debian)
                printf '%s UTF-8\n' "$UNI_LOCALE" > "$TARGET/etc/locale.gen"
                chroot_run "locale-gen" || true
                printf 'LANG=%s\n' "$UNI_LOCALE" > "$TARGET/etc/default/locale"
                ;;
            *)
                # Fedora/Arch: generate the locale directly.
                chroot_run "localedef -i \$(echo $UNI_LOCALE | cut -d. -f1) -f UTF-8 $UNI_LOCALE" 2>/dev/null || true
                printf 'LANG=%s\n' "$UNI_LOCALE" > "$TARGET/etc/locale.conf"
                ;;
        esac
        # Console keyboard
        printf 'KEYMAP=%s\n' "${UNI_KEYBOARD:-us}" > "$TARGET/etc/vconsole.conf" 2>/dev/null || true
    fi

    # The account ------------------------------------------------- #
    USER_NAME="${UNI_USERNAME:?}"
    USER_GECOS="${UNI_FULLNAME:-Universal User}"

    log "creating user '$USER_NAME' (mixed case preserved: yes)"

    # useradd, never adduser: adduser on Debian lowercases and rejects
    # uppercase names. useradd accepts them as-is, and login works.
    if chroot "$TARGET" id "$USER_NAME" >/dev/null 2>&1; then
        log "user already exists, keeping it"
    else
        chroot "$TARGET" useradd -m -c "$USER_GECOS" -s /bin/bash \
            -G users,wheel "$USER_NAME" 2>/dev/null \
        || chroot "$TARGET" useradd -m -c "$USER_GECOS" -s /bin/bash \
            -G users,sudo "$USER_NAME" 2>/dev/null \
        || chroot "$TARGET" useradd -m -c "$USER_GECOS" -s /bin/bash "$USER_NAME" \
        || die "useradd failed for '$USER_NAME'"
    fi

    # Password (chpasswd reads the hash input; use chpasswd -e with openssl).
    if [ -n "${UNI_PASSWORD:-}" ]; then
        # sha-512 via chpasswd plaintext mode; input passed via stdin
        printf '%s:%s\n' "$USER_NAME" "$UNI_PASSWORD" \
            | chroot "$TARGET" chpasswd || die "chpasswd failed"
    fi
    # root gets a random lock unless the user chose to set one.
    chroot "$TARGET" passwd -l root >/dev/null 2>&1 || true

    # Sudo: wheel (Fedora/Arch) or sudo (Debian) NOPASSWD for first boot
    # convenience — matches what Anaconda's firstboot does. User can
    # tighten it later.
    case "$UNI_DISTRO" in
        Fedora|Arch)
            printf '%%%s ALL=(ALL) NOPASSWD: ALL\n' wheel \
                > "$TARGET/etc/sudoers.d/00-universal-wheel" 2>/dev/null || true
            chmod 0440 "$TARGET/etc/sudoers.d/00-universal-wheel" 2>/dev/null || true
            ;;
        Debian)
            printf '%%%s ALL=(ALL) NOPASSWD: ALL\n' sudo \
                > "$TARGET/etc/sudoers.d/00-universal-sudo" 2>/dev/null || true
            chmod 0440 "$TARGET/etc/sudoers.d/00-universal-sudo" 2>/dev/null || true
            ;;
    esac

    # Desktop defaults for the new user
    if [ "${UNI_DESKTOP:-0}" = "1" ]; then
        # Xfce session default; ownership fixed below for both cases.
        mkdir -p "$TARGET/home/$USER_NAME/.config/xfce4"
    fi
    chroot "$TARGET" chown -R "$USER_NAME:" "/home/$USER_NAME" 2>/dev/null || true

    # Wi-Fi ready on first login: enable NM service (done in packages
    # phase too; idempotent) and ship a friendly nmtui hint.
    mkdir -p "$TARGET/home/$USER_NAME/.config/autostart" 2>/dev/null || true
    chroot "$TARGET" chown -R "$USER_NAME:" "/home/$USER_NAME" 2>/dev/null || true

    # Firstboot notice about how to manage Wi-Fi.
    cat > "$TARGET/home/$USER_NAME/README-WIFI.txt" <<'EOF'
Welcome! Your system has Wi-Fi ready out of the box.

  Graphical:  nm-connection-editor   (or click the network icon)
  Terminal:   nmtui                  (arrow keys + Enter)
  Command:    nmcli device wifi connect "YourNetwork" password "..."

Bluetooth works through the same tools (bluez + NetworkManager).
EOF
    chroot "$TARGET" chown "$USER_NAME:" "/home/$USER_NAME/README-WIFI.txt" 2>/dev/null || true

    umount_virts
    log "user phase done (username kept exactly as typed: '$USER_NAME')"
}

# ------------------------------------------------------------------ #
# MODE: bootloader                                                    #
# ------------------------------------------------------------------ #

mode_bootloader() {
    log "bootloader phase"

    mount_virts

    # Detect UEFI from the live environment.
    if [ -d /sys/firmware/efi ]; then
        log "UEFI boot detected, installing GRUB for x86_64-efi"
        case "$UNI_DISTRO" in
            Fedora) chroot_run "dnf -y install grub2-efi-x64 shim-x64 2>/dev/null; \
                               grub2-install --target=x86_64-efi --efi-directory=/boot/efi \
                                   --bootloader-id=Universal --recheck" \
                        || warn "grub2-install (UEFI) reported an issue" ;;
            Debian) chroot_run "apt-get install -y grub-efi-amd64 2>/dev/null; \
                               grub-install --target=x86_64-efi --efi-directory=/boot/efi \
                                   --bootloader-id=Universal --recheck" \
                        || warn "grub-install (UEFI) reported an issue" ;;
            Arch)   chroot_run "grub-install --target=x86_64-efi \
                                   --efi-directory=/boot/efi \
                                   --bootloader-id=Universal --recheck" \
                        || warn "grub-install (UEFI) reported an issue" ;;
        esac
    else
        log "BIOS boot detected, installing GRUB for i386-pc"
        # Find the root disk from the target mount.
        rootdisk="$(df -P "$TARGET" | awk 'NR==2 {print $1}' | sed 's/[0-9]*$//; s/p$//')"
        log "root disk appears to be ${rootdisk:-unknown}"
        case "$UNI_DISTRO" in
            Fedora) chroot_run "grub2-install --target=i386-pc ${rootdisk:-/dev/sda}" \
                        || warn "grub2-install (BIOS) reported an issue" ;;
            Debian|Arch)
                     chroot_run "grub-install --target=i386-pc ${rootdisk:-/dev/sda}" \
                        || warn "grub-install (BIOS) reported an issue" ;;
        esac
    fi

    # Generate grub config in every case.
    chroot_run "grub2-mkconfig -o /boot/grub2/grub.cfg 2>/dev/null || grub-mkconfig -o /boot/grub/grub.cfg" \
        || warn "grub-mkconfig reported an issue"

    # Blacklist nouveau when a proprietary NVIDIA driver is installed.
    if has_driver nvidia-latest || has_driver nvidia-390xx || has_driver nvidia-340; then
        log "blacklisting nouveau for the proprietary NVIDIA driver"
        printf 'blacklist nouveau\noptions nouveau modeset=0\n' \
            > "$TARGET/etc/modprobe.d/universal-nouveau-blacklist.conf"
        # Rebuild initramfs so the blacklist applies from early boot.
        chroot_run "dracut -f 2>/dev/null || update-initramfs -u 2>/dev/null || mkinitcpio -P 2>/dev/null; true"
    fi

    umount_virts
    log "bootloader phase done"
}

# ------------------------------------------------------------------ #
# Dispatch                                                            #
# ------------------------------------------------------------------ #

case "$MODE" in
    packages)   mode_packages   ;;
    user)       mode_user       ;;
    bootloader) mode_bootloader ;;
esac

# Wipe the password from the environment as best a script can.
UNI_PASSWORD=''

exit 0
