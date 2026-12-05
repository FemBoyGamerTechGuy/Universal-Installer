#!/bin/sh
# Universal Linux Installer — Arch ISO builder
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Builds a bootable "Universal Installer for Arch" ISO. Arch is rolling,
# so there is no release to detect. Best run on an Arch host (pacstrap
# required); the script stays POSIX-sh portable.
#
# Usage:
#   sudo sh scripts/uni-iso-arch.sh
#
# See uni-iso-fedora.sh for the layout rationale.

set -u

SCRIPT_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"
. "$SCRIPT_DIR/uni-iso-common.sh"

uni_iso_require_root
uni_iso_require_tools "pacstrap" "mksquashfs" "chroot" "mkfs.vfat"
uni_iso_require_online
uni_iso_setup_dirs

printf '==> Building Universal Installer for Arch Linux (rolling)\n'

ROOTFS="$UNI_ISO_WORK/rootfs-arch"
ISODIR="$UNI_ISO_WORK/iso-arch"

# ------------------------------------------------------------------ #
# Bootstrap                                                           #
# ------------------------------------------------------------------ #

if [ -d "$ROOTFS/usr/bin" ]; then
    printf '==> Reusing existing rootfs\n'
else
    printf '==> pacstrap base rootfs…\n'
    mkdir -p "$ROOTFS"
    pacstrap -c -M "$ROOTFS" base linux linux-firmware \
        networkmanager nm-connection-editor wpa_supplicant iwd wireless-regdb \
        xorg-server xfce4 lightdm lightdm-gtk-greeter gtk4 libadwaita \
        sudo nano openssh curl \
        dosfstools e2fsprogs grub efibootmgr parted util-linux file less \
        gcc pkg-config gtk4 glib2 meson \
        >"$UNI_ISO_WORK/pacstrap.log" 2>&1 || {
            echo "ERROR: pacstrap failed; see $UNI_ISO_WORK/pacstrap.log" >&2
            exit 1
        }
fi

mount --rbind /dev  "$ROOTFS/dev"  && mount --make-rslave "$ROOTFS/dev"
mount -t proc /proc "$ROOTFS/proc"
mount --rbind /sys  "$ROOTFS/sys"  && mount --make-rslave "$ROOTFS/sys"
cp /etc/resolv.conf "$ROOTFS/etc/resolv.conf" 2>/dev/null || true

chroot_run() { chroot "$ROOTFS" /bin/sh -c "$1"; }

printf '==> Building universal-installer…\n'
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
    || { echo "ERROR: build failed inside Arch rootfs." >&2; exit 1; }

# ------------------------------------------------------------------ #
# Live session                                                        #
# ------------------------------------------------------------------ #

chroot_run 'useradd -m -c "Live User" liveuser' 2>/dev/null || true
printf 'liveuser:live\n' | chroot "$ROOTFS" chpasswd
chroot_run 'usermod -aG wheel liveuser'
printf '%%wheel ALL=(ALL) NOPASSWD: ALL\n' > "$ROOTFS/etc/sudoers.d/00-live"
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

for svc in NetworkManager lightdm; do
    ln -sf "/usr/lib/systemd/system/$svc.service" \
        "$ROOTFS/etc/systemd/system/multi-user.target.wants/$svc.service" 2>/dev/null
done
: > "$ROOTFS/etc/machine-id"

# Arch live-boot via mkinitcpio archiso hooks when available; plain
# fallback: standard initramfs + copytoram handled by our LABEL.
printf '==> initramfs…\n'
if pacman -r "$ROOTFS" -Qq archiso >/dev/null 2>&1 || \
   [ -e "$ROOTFS/usr/lib/initcpio/hooks/archiso" ]; then
    chroot_run 'mkinitcpio -p linux' || { echo "ERROR: mkinitcpio failed." >&2; exit 1; }
else
    DEBIAN_FRONTEND=noninteractive chroot_run \
        'pacman -Sy --noconfirm archiso && mkinitcpio -p linux' \
        || { echo "ERROR: could not install archiso hooks." >&2; exit 1; }
fi

umount -R "$ROOTFS/dev" "$ROOTFS/proc" "$ROOTFS/sys" 2>/dev/null

# ------------------------------------------------------------------ #
# ISO layout                                                          #
# ------------------------------------------------------------------ #

printf '==> SquashFS…\n'
mkdir -p "$ISODIR/arch" "$ISODIR/isolinux" "$ISODIR/images"
mksquashfs "$ROOTFS" "$ISODIR/arch/x86_64.sfs" \
    -comp xz -no-progress \
    -e "usr/share/doc" "usr/share/man" "var/cache" \
    2>/dev/null

KVER="$(ls "$ROOTFS/lib/modules" | head -1)"
cp "$ROOTFS/boot/vmlinuz-$KVER" "$ISODIR/isolinux/vmlinuz"
cp "$ROOTFS/boot/initramfs-linux.img" "$ISODIR/isolinux/initrd.img"

ISOLINUX_BIN=""
for p in "$ROOTFS/usr/lib/syslinux/bios/isolinux.bin" \
         /usr/lib/syslinux/bios/isolinux.bin \
         /usr/share/syslinux/isolinux.bin; do
    [ -e "$p" ] && ISOLINUX_BIN="$p" && break
done
[ -n "$ISOLINUX_BIN" ] || {
    echo "ERROR: isolinux.bin not found (pacman -S syslinux)." >&2
    exit 1
}
cp "$ISOLINUX_BIN" "$ISODIR/isolinux/"
for f in ldlinux.c32 libcom32.c32 libutil.c32 vesamenu.c32; do
    for p in "$ROOTFS/usr/lib/syslinux/bios/$f" \
             /usr/lib/syslinux/bios/"$f"; do
        [ -e "$p" ] && cp "$p" "$ISODIR/isolinux/" && break
    done
done

cat > "$ISODIR/isolinux/isolinux.cfg" <<'EOF'
UI vesamenu.c32
MENU TITLE Universal Linux Installer — Arch Edition
DEFAULT universal
TIMEOUT 50

LABEL universal
  MENU LABEL ^Universal Installer for Arch Linux
  KERNEL /isolinux/vmlinuz
  APPEND initrd=/isolinux/initrd.img archisobasedir=arch archisolabel=UNI_ARCH quiet

LABEL universal-nomodeset
  MENU LABEL Universal Installer (safe graphics)
  KERNEL /isolinux/vmlinuz
  APPEND initrd=/isolinux/initrd.img archisobasedir=arch archisolabel=UNI_ARCH nomodeset quiet
EOF

mkdir -p "$ISODIR/EFI/BOOT"
for p in "$ROOTFS/usr/lib/grub/x86_64-efi-signed/grubx64.efi" \
         "$ROOTFS/boot/grub/x86_64-efi/grubx64.efi"; do
    [ -e "$p" ] && cp "$p" "$ISODIR/EFI/BOOT/BOOTX64.EFI" && break
done
cat > "$ISODIR/EFI/BOOT/grub.cfg" <<'EOF'
set default=0
set timeout=5
menuentry "Universal Installer for Arch Linux" {
    linux /isolinux/vmlinuz archisobasedir=arch archisolabel=UNI_ARCH quiet
    initrd /isolinux/initrd.img
}
EOF

EFI_IMG="$ISODIR/images/efiboot.img"
dd if=/dev/zero of="$EFI_IMG" bs=1M count=8 2>/dev/null
mkfs.vfat -n UNIEFI "$EFI_IMG" >/dev/null

OUT_ISO="$UNI_ISO_OUT/universal-installer-arch-x86_64.iso"
printf '==> Mastering ISO…\n'
uni_iso_make_xorriso "$ISODIR" "$OUT_ISO" "UNI_ARCH" "images/efiboot.img"

printf '\n✓ ISO ready: %s  (%s)\n' "$OUT_ISO" "$(uni_iso_sizeof "$OUT_ISO")"
