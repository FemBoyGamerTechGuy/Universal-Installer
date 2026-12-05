#!/bin/sh
# Universal Linux Installer — Fedora ISO builder
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Builds a bootable "Universal Installer for Fedora" ISO on the user's
# own machine (any distro), fully portable: Fedora, Debian, Arch hosts
# all work. The ISO boots into a minimal live X11 session that starts
# the GTK4 universal-installer GUI.
#
# Usage:
#   sudo sh scripts/uni-iso-fedora.sh [--release N] [--no-gui-build]
#
# Environment overrides:
#   UNI_ISO_WORK   work dir     (default ./uni-iso-build)
#   UNI_ISO_OUT    output dir   (default ./out)
#   UNI_ISO_MIRROR dnf baseurl  (default: official mirrorlist)
#
# Requirements on the build host: dnf or systemd-nspawn-less bootstrap
# is NOT needed — we bootstrap Fedora with dnf --installroot if dnf
# exists, otherwise via the official Fedora container image with
# podman/docker. xorriso + isolinux/syslinux for the ISO image.

set -u

SCRIPT_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"
. "$SCRIPT_DIR/uni-iso-common.sh"

# ------------------------------------------------------------------ #
# Args                                                                #
# ------------------------------------------------------------------ #

RELEASE=""
BUILD_GUI=1
for arg in "$@"; do
    case "$arg" in
        --release)   : ;;  # value comes as next arg — handled below
        --release=*) RELEASE="${arg#*=}" ;;
        --no-gui-build) BUILD_GUI=0 ;;
        -h|--help)
            sed -n '2,20p' "$0"; exit 0 ;;
        *) RELEASE="$arg" ;;
    esac
done

uni_iso_require_root
uni_iso_require_tools "mount" "umount" "chroot"
uni_iso_require_online
uni_iso_setup_dirs

# ------------------------------------------------------------------ #
# Resolve the latest stable Fedora release                            #
# ------------------------------------------------------------------ #

if [ -z "$RELEASE" ]; then
    printf '==> Detecting the latest stable Fedora release…\n'
    RELEASE="$(uni_iso_fedora_latest)" || exit 1
fi
printf '==> Building Universal Installer for Fedora %s\n' "$RELEASE"

ROOTFS="$UNI_ISO_WORK/rootfs"
ISODIR="$UNI_ISO_WORK/iso"

# ------------------------------------------------------------------ #
# Bootstrap a minimal Fedora rootfs                                   #
# ------------------------------------------------------------------ #

bootstrap_with_dnf() {
    command -v dnf5 >/dev/null 2>&1 && tool=dnf5 || tool=dnf
    printf '==> Bootstrapping Fedora %s rootfs with %s\n' "$RELEASE" "$tool"
    "$tool" --installroot="$ROOTFS" --releasever="$RELEASE" \
        --assumeyes --setopt=install_weak_deps=False \
        --disablerepo='*' --enablerepo='fedora,updates' \
        install @core linux-firmware \
        NetworkManager NetworkManager-wifi NetworkManager-bluetooth \
        NetworkManager-tui linux-firmware-network \
        xorg-x11-server-Xorg xorg-x11-xinit xfce4-session xfce4-panel \
        xfwm4 lightdm-gtk gtk4 libadwaita sudo nano openssh-clients \
        dosfstools e2fsprogs grub2-efi-x64 shim-x64 grub2-tools \
        efibootmgr parted util-linux sfdisk file less \
        >"$UNI_ISO_WORK/bootstrap.log" 2>&1 || {
            echo "ERROR: dnf bootstrap failed; see $UNI_ISO_WORK/bootstrap.log" >&2
            exit 1
        }
}

bootstrap_with_container() {
    # On non-Fedora hosts without dnf: use the official container image.
    RUNNER=""
    command -v podman >/dev/null 2>&1 && RUNNER=podman
    command -v docker >/dev/null 2>&1 && RUNNER="${RUNNER:-docker}"
    [ -n "$RUNNER" ] || {
        echo "ERROR: no dnf, no podman/docker. Install one of them (or run this" >&2
        echo "on any Fedora machine) to build the ISO." >&2
        exit 1
    }
    printf '==> Bootstrapping Fedora %s rootfs with %s\n' "$RELEASE" "$RUNNER"
    mkdir -p "$ROOTFS"
    "$RUNNER" run --rm \
        -v "$ROOTFS":/rootfs:Z \
        "registry.fedoraproject.org/fedora:$RELEASE" \
        /bin/bash -c "
            dnf -y --installroot /rootfs --releasever $RELEASE \
                --setopt=install_weak_deps=False \
                --disablerepo='*' --enablerepo='fedora,updates' \
                install @core linux-firmware \
                NetworkManager NetworkManager-wifi NetworkManager-bluetooth \
                NetworkManager-tui linux-firmware-network \
                xorg-x11-server-Xorg xorg-x11-xinit xfce4-session xfce4-panel \
                xfwm4 lightdm-gtk gtk4 libadwaita sudo nano openssh-clients \
                dosfstools e2fsprogs grub2-efi-x64 shim-x64 grub2-tools \
                efibootmgr parted util-linux file less \
            && dnf -y --installroot /rootfs --releasever $RELEASE clean all
        " >"$UNI_ISO_WORK/bootstrap.log" 2>&1 || {
            echo "ERROR: container bootstrap failed; see $UNI_ISO_WORK/bootstrap.log" >&2
            exit 1
        }
}

if [ -d "$ROOTFS/usr" ] && [ -e "$ROOTFS/usr/bin/bash" ]; then
    printf '==> Reusing existing rootfs (%s)\n' "$ROOTFS"
else
    if command -v dnf >/dev/null 2>&1 || command -v dnf5 >/dev/null 2>&1; then
        bootstrap_with_dnf
    else
        bootstrap_with_container
    fi
fi

# ------------------------------------------------------------------ #
# Build & install the installer binary                                #
# ------------------------------------------------------------------ #

install_gui() {
    printf '==> Building universal-installer GUI…\n'
    # Build inside the target rootfs so the binary matches its libs.
    for f in "$SCRIPT_DIR"/../src/core/*.c "$SCRIPT_DIR"/../src/gui/*.c; do
        [ -e "$f" ] || continue
        cp "$f" "$ROOTFS/tmp/" 2>/dev/null || true
    done
    # Simpler robust path: copy the whole source tree.
    mkdir -p "$ROOTFS/tmp/uni-src"
    cp -r "$SCRIPT_DIR"/../src "$SCRIPT_DIR"/../data \
          "$SCRIPT_DIR"/scripts "$ROOTFS/tmp/uni-src/" 2>/dev/null

    chroot_run() { chroot "$ROOTFS" /bin/sh -c "$1"; }

    mount --rbind /dev  "$ROOTFS/dev"  && mount --make-rslave "$ROOTFS/dev"
    mount -t proc /proc "$ROOTFS/proc"
    mount --rbind /sys  "$ROOTFS/sys"  && mount --make-rslave "$ROOTFS/sys"

    chroot_run 'cd /tmp/uni-src && \
        gcc -O2 -std=c11 -D_GNU_SOURCE $(pkg-config --cflags gtk4) \
            src/core/*.c src/gui/*.c $(pkg-config --libs gtk4) \
            data-gresource-compile 2>/dev/null || true'

    # The portable build: compile resources first, then everything.
    chroot_run 'cd /tmp/uni-src && \
        glib-compile-resources --sourcedir=data \
            --generate-source --target=/tmp/uni-res.c \
            data/uni-installer.gresource.xml && \
        gcc -O2 -std=c11 -D_GNU_SOURCE \
            $(pkg-config --cflags gtk4 gio-2.0) \
            src/core/*.c src/gui/*.c /tmp/uni-res.c \
            $(pkg-config --libs gtk4 gio-2.0 gthread-2.0) \
            -o /usr/local/bin/universal-installer && \
        gcc -O2 -std=c11 -D_GNU_SOURCE \
            $(pkg-config --cflags gio-2.0) \
            src/core/*.c src/cli/main.c \
            $(pkg-config --libs gio-2.0 gthread-2.0) \
            -o /usr/local/bin/uni-install && \
        install -m 0755 scripts/chroot-post.sh \
            /usr/local/lib/universal-installer/chroot-post.sh 2>/dev/null || \
        mkdir -p /usr/local/lib/universal-installer && \
        install -m 0755 scripts/chroot-post.sh \
            /usr/local/lib/universal-installer/chroot-post.sh' \
        || { echo "ERROR: GUI build inside rootfs failed." >&2; exit 1; }

    umount -R "$ROOTFS/dev" "$ROOTFS/proc" "$ROOTFS/sys" 2>/dev/null
    rm -rf "$ROOTFS/tmp/uni-src"
}

if [ "$BUILD_GUI" = "1" ]; then
    install_gui
else
    printf '==> Skipping GUI build (--no-gui-build)\n'
fi

# ------------------------------------------------------------------ #
# Live session plumbing                                               #
# ------------------------------------------------------------------ #

printf '==> Configuring the live session…\n'

# Autostart the installer on the X11 desktop.
mkdir -p "$ROOTFS/etc/xdg/autostart"
cat > "$ROOTFS/etc/xdg/autostart/universal-installer.desktop" <<'EOF'
[Desktop Entry]
Type=Application
Name=Universal Linux Installer
Comment=Install Fedora (or Debian/Arch) the easy way
Exec=sudo universal-installer
Icon=computer
Terminal=false
Categories=System;
EOF

# Live user (autologin) — password "live", sudo without password.
chroot "$ROOTFS" useradd -m -c "Live User" liveuser 2>/dev/null || true
printf 'liveuser:live\n' | chroot "$ROOTFS" chpasswd
chroot "$ROOTFS" usermod -aG wheel liveuser
printf '%%wheel ALL=(ALL) NOPASSWD: ALL\n' > "$ROOTFS/etc/sudoers.d/00-live"
chmod 440 "$ROOTFS/etc/sudoers.d/00-live"

# LightDM autologin into Xfce (X11, not Wayland — per project goal).
mkdir -p "$ROOTFS/etc/lightdm"
cat > "$ROOTFS/etc/lightdm/lightdm.conf" <<'EOF'
[Seat:*]
autologin-user=liveuser
autologin-user-timeout=0
autologin-session=xfce
user-session=xfce
session-wrapper=/etc/X11/Xsession
EOF

# NetworkManager drives Wi-Fi from the live session.
chroot "$ROOTFS" systemctl enable NetworkManager 2>/dev/null
chroot "$ROOTFS" systemctl enable lightdm 2>/dev/null

# Wi-Fi works in the LIVE session too — iwd backend fallback.
mkdir -p "$ROOTFS/etc/NetworkManager/conf.d"
cat > "$ROOTFS/etc/NetworkManager/conf.d/00-wifi.conf" <<'EOF'
[device]
wifi.backend=wpa_supplicant
EOF

# sysusers / machine-id for the live boot.
: > "$ROOTFS/etc/machine-id"

# ------------------------------------------------------------------ #
# Kernel + initramfs for the ISO                                      #
# ------------------------------------------------------------------ #

printf '==> Preparing kernel & initramfs…\n'
KVER="$(ls "$ROOTFS/lib/modules" | head -1)"
[ -n "$KVER" ] || { echo "ERROR: no kernel found in rootfs." >&2; exit 1; }
printf '    kernel: %s\n' "$KVER"

# Dracut with live-boot support.
mount --rbind /dev  "$ROOTFS/dev"  && mount --make-rslave "$ROOTFS/dev"
mount -t proc /proc "$ROOTFS/proc"
mount --rbind /sys  "$ROOTFS/sys"  && mount --make-rslave "$ROOTFS/sys"
chroot "$ROOTFS" dracut --force --no-hostonly \
    --add "dmsquash-live" \
    "/boot/initramfs-live.img" "$KVER" || {
        echo "ERROR: dracut failed (is dracut-live installed?)" >&2
        exit 1
    }
umount -R "$ROOTFS/dev" "$ROOTFS/proc" "$ROOTFS/sys" 2>/dev/null

# ------------------------------------------------------------------ #
# SquashFS + ISO layout                                               #
# ------------------------------------------------------------------ #

printf '==> Creating SquashFS (this takes a while)…\n'
# Exclude heavy caches to keep the ISO lean.
mksquashfs "$ROOTFS" "$ISODIR/LiveOS/squashfs.img" \
    -comp xz -no-progress \
    -e "usr/share/doc" "usr/share/man" "var/cache" "root/.cache" \
    2>/dev/null || {
    echo "ERROR: mksquashfs failed. Install squashfs-tools." >&2
    exit 1
}
mkdir -p "$ISODIR/LiveOS"  # in case it did not exist

# Kernel + initramfs into the ISO tree.
mkdir -p "$ISODIR/isolinux" "$ISODIR/images"
cp "$ROOTFS/boot/vmlinuz-$KVER" "$ISODIR/isolinux/vmlinuz"
cp "$ROOTFS/boot/initramfs-live.img" "$ISODIR/isolinux/initrd.img"

# ------------------------------------------------------------------ #
# Bootloader files                                                    #
# ------------------------------------------------------------------ #

# isolinux (BIOS)
ISOLINUX_BIN=""
for p in "$ROOTFS/usr/share/syslinux/isolinux.bin" \
         "$ROOTFS/usr/lib/ISOLINUX/isolinux.bin" \
         /usr/share/syslinux/isolinux.bin \
         /usr/lib/ISOLINUX/isolinux.bin; do
    [ -e "$p" ] && ISOLINUX_BIN="$p" && break
done
[ -n "$ISOLINUX_BIN" ] || {
    echo "ERROR: isolinux.bin not found. Install syslinux on the host or in the rootfs." >&2
    exit 1
}
cp "$ISOLINUX_BIN" "$ISODIR/isolinux/"
for f in ldlinux.c32 libcom32.c32 libutil.c32 vesamenu.c32; do
    for p in "$ROOTFS/usr/share/syslinux/$f" \
             "$ROOTFS/usr/lib/syslinux/modules/bios/$f" \
             /usr/share/syslinux/"$f"; do
        [ -e "$p" ] && cp "$p" "$ISODIR/isolinux/" && break
    done
done

cat > "$ISODIR/isolinux/isolinux.cfg" <<'EOF'
DEFAULT universal
PROMPT 0
TIMEOUT 50

LABEL universal
  MENU LABEL ^Universal Installer for Fedora
  KERNEL /isolinux/vmlinuz
  APPEND initrd=/isolinux/initrd.img root=live:CDLABEL=UNI_FEDORA ro rd.live.image rd.live.overlay.overlayfs quiet

LABEL universal-nomodeset
  MENU LABEL Universal Installer (safe graphics, ^nomodeset)
  KERNEL /isolinux/vmlinuz
  APPEND initrd=/isolinux/initrd.img root=live:CDLABEL=UNI_FEDORA ro rd.live.image rd.live.overlay.overlayfs nomodeset quiet

LABEL memtest
  MENU LABEL ^Memory test
  KERNEL /isolinux/memtest
EOF

cat > "$ISODIR/isolinux/menu.txt" <<'EOF'
UI vesamenu.c32
MENU TITLE Universal Linux Installer — Fedora Edition
MENU BACKGROUND /isolinux/boot.png
MENU COLOR title 1;36;44 #FF51A2DA #00000000
TIMEOUT 80
EOF
# Merge menu.txt into isolinux.cfg (keep one file, simple).
cat "$ISODIR/isolinux/menu.txt" "$ISODIR/isolinux/isolinux.cfg" \
    > "$ISODIR/isolinux/isolinux.cfg.new" && \
    mv "$ISODIR/isolinux/isolinux.cfg.new" "$ISODIR/isolinux/isolinux.cfg"
rm -f "$ISODIR/isolinux/menu.txt"

# GRUB (UEFI) — from the rootfs grub2-efi-x64.
if [ -e "$ROOTFS/boot/efi/EFI/fedora/grubx64.efi" ] || \
   [ -e "$ROOTFS/usr/lib/grub/x86_64-efi-signed/grubx64.efi" ] || \
   [ -e "$ROOTFS/boot/grub2/grubx64.efi" ]; then
    printf '==> Adding UEFI boot support…\n'
    mkdir -p "$ISODIR/EFI/BOOT" "$ISODIR/images"
    for p in "$ROOTFS/boot/efi/EFI/fedora/grubx64.efi" \
             "$ROOTFS/usr/lib/grub/x86_64-efi-signed/grubx64.efi" \
             "$ROOTFS/boot/grub2/grubx64.efi"; do
        [ -e "$p" ] && cp "$p" "$ISODIR/EFI/BOOT/BOOTX64.EFI" && break
    done
    # shim for Secure Boot
    for p in "$ROOTFS/boot/efi/EFI/fedora/shimx64.efi" \
             "$ROOTFS/usr/share/shim/x86_64-efi/shimx64.efi"; do
        if [ -e "$p" ]; then
            cp "$p" "$ISODIR/EFI/BOOT/"
            # shim loads grubx64.efi next to it
            cp "$ISODIR/EFI/BOOT/BOOTX64.EFI" "$ISODIR/EFI/BOOT/grubx64.efi" 2>/dev/null
            cp "$p" "$ISODIR/EFI/BOOT/BOOTX64.EFI"
            break
        fi
    done
    cat > "$ISODIR/EFI/BOOT/grub.cfg" <<'EOF'
set default=0
set timeout=5
menuentry "Universal Installer for Fedora" {
    linux /isolinux/vmlinuz root=live:CDLABEL=UNI_FEDORA ro rd.live.image rd.live.overlay.overlayfs quiet
    initrd /isolinux/initrd.img
}
menuentry "Universal Installer (safe graphics)" {
    linux /isolinux/vmlinuz root=live:CDLABEL=UNI_FEDORA ro rd.live.image rd.live.overlay.overlayfs nomodeset quiet
    initrd /isolinux/initrd.img
}
EOF
fi

# ------------------------------------------------------------------ #
# Master the ISO                                                      #
# ------------------------------------------------------------------ #

OUT_ISO="$UNI_ISO_OUT/universal-installer-fedora-$RELEASE-x86_64.iso"
printf '==> Mastering ISO: %s\n' "$OUT_ISO"

EFI_IMG=""
if [ -e "$ISODIR/EFI/BOOT/BOOTX64.EFI" ]; then
    # Build a small ESP image for eltorito UEFI boot.
    EFI_IMG="$ISODIR/images/efiboot.img"
    dd if=/dev/zero of="$EFI_IMG" bs=1M count=8 2>/dev/null
    mkfs.vfat -n UNIEFI "$EFI_IMG" >/dev/null 2>&1 || {
        echo "ERROR: mkfs.vfat failed (install dosfstools)." >&2
        exit 1
    }
fi

uni_iso_make_xorriso "$ISODIR" "$OUT_ISO" "UNI_FEDORA" "${EFI_IMG:+images/efiboot.img}"

printf '\n✓ ISO ready: %s  (%s)\n' "$OUT_ISO" "$(uni_iso_sizeof "$OUT_ISO")"
printf '  Write it to a USB stick with e.g.:\n'
printf '    sudo dd if=%s of=/dev/sdX bs=4M status=progress oflag=sync\n' "$OUT_ISO"
printf '  or use Fedora Media Writer / Ventoy / balenaEtcher.\n'
