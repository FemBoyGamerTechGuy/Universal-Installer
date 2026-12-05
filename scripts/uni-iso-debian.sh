#!/bin/sh
# Universal Linux Installer — Debian ISO builder
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Builds a bootable "Universal Installer for Debian" ISO on the user's
# own machine. Portable: needs only debootstrap + standard tools, so it
# runs on Debian/Ubuntu hosts (and Fedora hosts that have debootstrap).
#
# Usage:
#   sudo sh scripts/uni-iso-debian.sh [--release N]
#
# See uni-iso-fedora.sh for the layout rationale.

set -u

SCRIPT_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"
. "$SCRIPT_DIR/uni-iso-common.sh"

RELEASE=""
for arg in "$@"; do
    case "$arg" in
        --release=*) RELEASE="${arg#*=}" ;;
        -h|--help) sed -n '2,14p' "$0"; exit 0 ;;
        *) RELEASE="$arg" ;;
    esac
done

uni_iso_require_root
uni_iso_require_tools "debootstrap" "mksquashfs" "chroot" "mkfs.vfat"
uni_iso_require_online
uni_iso_setup_dirs

if [ -z "$RELEASE" ]; then
    printf '==> Detecting the latest Debian stable…\n'
    RELEASE="$(uni_iso_debian_latest)" || exit 1
fi
CODENAME="$(uni_iso_debian_codename "$RELEASE")"
printf '==> Building Universal Installer for Debian %s (%s)\n' "$RELEASE" "$CODENAME"

ROOTFS="$UNI_ISO_WORK/rootfs-deb"
ISODIR="$UNI_ISO_WORK/iso-deb"

# ------------------------------------------------------------------ #
# Bootstrap                                                           #
# ------------------------------------------------------------------ #

if [ -d "$ROOTFS/usr/bin" ]; then
    printf '==> Reusing existing rootfs\n'
else
    printf '==> debootstrap %s (takes a few minutes)…\n' "$CODENAME"
    debootstrap --include=locales,sudo,nano,ca-certificates,apt-transport-https \
        "$CODENAME" "$ROOTFS" https://deb.debian.org/debian \
        >"$UNI_ISO_WORK/debootstrap.log" 2>&1 || {
            echo "ERROR: debootstrap failed; see $UNI_ISO_WORK/debootstrap.log" >&2
            exit 1
        }
fi

mount --rbind /dev  "$ROOTFS/dev"  && mount --make-rslave "$ROOTFS/dev"
mount -t proc /proc "$ROOTFS/proc"
mount --rbind /sys  "$ROOTFS/sys"  && mount --make-rslave "$ROOTFS/sys"
cp /etc/resolv.conf "$ROOTFS/etc/resolv.conf"

chroot_run() { chroot "$ROOTFS" /bin/sh -c "$1"; }

printf '==> Installing packages (X11 + Wi-Fi that works out of the box)…\n'
cat > "$ROOTFS/etc/apt/sources.list" <<EOF
deb http://deb.debian.org/debian $CODENAME main contrib non-free non-free-firmware
deb http://security.debian.org/debian-security $CODENAME-security main contrib non-free non-free-firmware
EOF
chroot_run 'apt-get update' || { echo "ERROR: apt-get update failed." >&2; exit 1; }
DEBIAN_FRONTEND=noninteractive chroot_run '
    apt-get install -y --no-install-recommends \
        linux-image-amd64 linux-firmware \
        network-manager network-manager-gnome wpasupplicant wireless-regdb \
        firmware-linux firmware-linux-nonfree firmware-misc-nonfree \
        firmware-iwlwifi firmware-realtek firmware-brcm80211 firmware-atheros \
        firmware-mediatek \
        xserver-xorg xfce4 lightdm gtk4 libadwaita-1-0 \
        sudo nano openssh-client curl \
        dosfstools e2fsprogs grub-efi-amd64 grub2-common efibootmgr \
        parted util-linux file less \
        build-essential pkg-config libgtk-4-dev libglib2.0-dev \
        gcc meson glib-compile-resources squashfs-tools \
' || { echo "ERROR: package install failed." >&2; exit 1; }
chroot_run 'apt-get clean'

# ------------------------------------------------------------------ #
# Installer binary                                                    #
# ------------------------------------------------------------------ #

printf '==> Building universal-installer inside the rootfs…\n'
mkdir -p "$ROOTFS/tmp/uni-src"
cp -r "$SCRIPT_DIR"/../src "$SCRIPT_DIR"/../data "$SCRIPT_DIR"/scripts \
      "$ROOTFS/tmp/uni-src/"

chroot_run 'cd /tmp/uni-src && \
    glib-compile-resources --sourcedir=data \
        --generate-source --target=/tmp/uni-res.c \
        data/uni-installer.gresource.xml && \
    gcc -O2 -std=c11 -D_GNU_SOURCE $(pkg-config --cflags gtk4 gio-2.0) \
        src/core/*.c src/gui/*.c /tmp/uni-res.c \
        $(pkg-config --libs gtk4 gio-2.0 gthread-2.0) -pthread \
        -o /usr/local/bin/universal-installer && \
    gcc -O2 -std=c11 -D_GNU_SOURCE $(pkg-config --cflags gio-2.0) \
        src/core/*.c src/cli/main.c \
        $(pkg-config --libs gio-2.0 gthread-2.0) -pthread \
        -o /usr/local/bin/uni-install && \
    mkdir -p /usr/local/lib/universal-installer && \
    install -m 0755 scripts/chroot-post.sh \
        /usr/local/lib/universal-installer/chroot-post.sh' \
    || { echo "ERROR: build failed inside Debian rootfs." >&2; exit 1; }

# ------------------------------------------------------------------ #
# Live session                                                        #
# ------------------------------------------------------------------ #

chroot "$ROOTFS" useradd -m -c "Live User" liveuser 2>/dev/null || true
printf 'liveuser:live\n' | chroot "$ROOTFS" chpasswd
chroot "$ROOTFS" usermod -aG sudo liveuser
printf '%%sudo ALL=(ALL) NOPASSWD: ALL\n' > "$ROOTFS/etc/sudoers.d/00-live"
chmod 440 "$ROOTFS/etc/sudoers.d/00-live"

mkdir -p "$ROOTFS/etc/xdg/autostart"
cat > "$ROOTFS/etc/xdg/autostart/universal-installer.desktop" <<'EOF'
[Desktop Entry]
Type=Application
Name=Universal Linux Installer
Exec=sudo universal-installer
Icon=computer
Terminal=false
Categories=System;
EOF

mkdir -p "$ROOTFS/etc/lightdm"
cat > "$ROOTFS/etc/lightdm/lightdm.conf" <<'EOF'
[Seat:*]
autologin-user=liveuser
autologin-user-timeout=0
user-session=xfce
EOF

# Debian: enable services via symlink (no systemd in chroot reliably).
for svc in NetworkManager lightdm; do
    ln -sf "/lib/systemd/system/$svc.service" \
        "$ROOTFS/etc/systemd/system/multi-user.target.wants/$svc.service" 2>/dev/null
done
: > "$ROOTFS/etc/machine-id"

# Kernel + initramfs (live-boot).
printf '==> initramfs (live-boot)…\n'
DEBIAN_FRONTEND=noninteractive chroot_run \
    'apt-get install -y --no-install-recommends live-boot' \
    || { echo "ERROR: live-boot install failed." >&2; exit 1; }
chroot_run 'update-initramfs -u' || { echo "ERROR: update-initramfs failed." >&2; exit 1; }

umount -R "$ROOTFS/dev" "$ROOTFS/proc" "$ROOTFS/sys" 2>/dev/null

# ------------------------------------------------------------------ #
# ISO layout                                                          #
# ------------------------------------------------------------------ #

printf '==> SquashFS…\n'
mkdir -p "$ISODIR/LiveOS"
mksquashfs "$ROOTFS" "$ISODIR/LiveOS/squashfs.img" \
    -comp xz -no-progress \
    -e "usr/share/doc" "usr/share/man" "var/cache" "var/lib/apt/lists" \
    2>/dev/null

KVER="$(ls "$ROOTFS/lib/modules" | head -1)"
mkdir -p "$ISODIR/isolinux" "$ISODIR/images"
cp "$ROOTFS/boot/vmlinuz-$KVER" "$ISODIR/isolinux/vmlinuz"
cp "$ROOTFS/boot/initrd.img-$KVER" "$ISODIR/isolinux/initrd.img"

# isolinux from the rootfs or host.
ISOLINUX_BIN=""
for p in "$ROOTFS/usr/lib/ISOLINUX/isolinux.bin" \
         /usr/lib/ISOLINUX/isolinux.bin \
         /usr/share/syslinux/isolinux.bin; do
    [ -e "$p" ] && ISOLINUX_BIN="$p" && break
done
[ -n "$ISOLINUX_BIN" ] || {
    echo "ERROR: isolinux.bin not found (apt install isolinux)." >&2
    exit 1
}
cp "$ISOLINUX_BIN" "$ISODIR/isolinux/"
for f in ldlinux.c32 libcom32.c32 libutil.c32 vesamenu.c32; do
    for p in "$ROOTFS/usr/lib/syslinux/modules/bios/$f" \
             /usr/lib/syslinux/modules/bios/"$f" \
             /usr/share/syslinux/"$f"; do
        [ -e "$p" ] && cp "$p" "$ISODIR/isolinux/" && break
    done
done

cat > "$ISODIR/isolinux/isolinux.cfg" <<EOF
UI vesamenu.c32
MENU TITLE Universal Linux Installer — Debian $RELEASE
DEFAULT universal
TIMEOUT 50

LABEL universal
  MENU LABEL ^Universal Installer for Debian $RELEASE
  KERNEL /isolinux/vmlinuz
  APPEND initrd=/isolinux/initrd.img boot=live components quiet

LABEL universal-nomodeset
  MENU LABEL Universal Installer (safe graphics)
  KERNEL /isolinux/vmlinuz
  APPEND initrd=/isolinux/initrd.img boot=live components nomodeset quiet
EOF

# UEFI.
printf '==> UEFI boot…\n'
mkdir -p "$ISODIR/EFI/BOOT"
for p in "$ROOTFS/usr/lib/grub/x86_64-efi-signed/grubx64.efi" \
         "$ROOTFS/usr/lib/grub/x86_64-efi/grubx64.efi"; do
    [ -e "$p" ] && cp "$p" "$ISODIR/EFI/BOOT/BOOTX64.EFI" && break
done
cat > "$ISODIR/EFI/BOOT/grub.cfg" <<EOF
set default=0
set timeout=5
menuentry "Universal Installer for Debian $RELEASE" {
    linux /isolinux/vmlinuz boot=live components quiet
    initrd /isolinux/initrd.img
}
EOF

EFI_IMG="$ISODIR/images/efiboot.img"
dd if=/dev/zero of="$EFI_IMG" bs=1M count=8 2>/dev/null
mkfs.vfat -n UNIEFI "$EFI_IMG" >/dev/null

OUT_ISO="$UNI_ISO_OUT/universal-installer-debian-$RELEASE-amd64.iso"
printf '==> Mastering ISO…\n'
uni_iso_make_xorriso "$ISODIR" "$OUT_ISO" "UNI_DEBIAN" "images/efiboot.img"

printf '\n✓ ISO ready: %s  (%s)\n' "$OUT_ISO" "$(uni_iso_sizeof "$OUT_ISO")"
