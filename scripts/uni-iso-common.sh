#!/bin/sh
# Universal Linux Installer — shared ISO build helpers
# SPDX-License-Identifier: GPL-3.0-or-later
#
# POSIX sh, no bashisms: works on Fedora, Debian, Arch and busybox-ish
# environments alike. Sourced by uni-iso-fedora.sh / uni-iso-debian.sh /
# uni-iso-arch.sh.
#
# Every uni_iso_* function prints progress to stderr and fails loud.

# ------------------------------------------------------------------ #
# Preflight                                                           #
# ------------------------------------------------------------------ #

uni_iso_require_root() {
    if [ "$(id -u)" != "0" ]; then
        echo "ERROR: ISO build must run as root (uses mount, chroot)." >&2
        exit 1
    fi
}

uni_iso_require_tools() {
    missing=0
    for tool in "$@"; do
        if ! command -v "$tool" >/dev/null 2>&1; then
            echo "ERROR: required tool '$tool' not found." >&2
            missing=1
        fi
    done
    [ "$missing" = "0" ] || {
        echo "Install the missing tools and re-run." >&2
        exit 1
    }
}

# ------------------------------------------------------------------ #
# Workdir hygiene                                                     #
# ------------------------------------------------------------------ #

UNI_ISO_WORK="${UNI_ISO_WORK:-$PWD/uni-iso-build}"
UNI_ISO_OUT="${UNI_ISO_OUT:-$PWD/out}"

uni_iso_setup_dirs() {
    mkdir -p "$UNI_ISO_WORK/rootfs" "$UNI_ISO_WORK/iso" "$UNI_ISO_OUT"
}

uni_iso_cleanup() {
    # Unmount anything left under the work dir (best effort).
    for mnt in "$UNI_ISO_WORK/rootfs/proc" \
               "$UNI_ISO_WORK/rootfs/dev" \
               "$UNI_ISO_WORK/rootfs/sys" \
               "$UNI_ISO_WORK/rootfs/run"; do
        umount -R "$mnt" 2>/dev/null
    done
}

trap uni_iso_cleanup EXIT INT TERM

# ------------------------------------------------------------------ #
# Networking                                                          #
# ------------------------------------------------------------------ #

uni_iso_online() {
    # One fast, dependency-light connectivity probe.
    if command -v curl >/dev/null 2>&1; then
        curl -fsS -m 8 -o /dev/null https://fedoraproject.org 2>/dev/null && return 0
    elif command -v wget >/dev/null 2>&1; then
        wget -q -T 8 -O /dev/null https://fedoraproject.org 2>/dev/null && return 0
    fi
    return 1
}

uni_iso_require_online() {
    if ! uni_iso_online; then
        echo "ERROR: no internet connection. ISO builds download packages." >&2
        exit 1
    fi
}

# ------------------------------------------------------------------ #
# Latest stable release queries (must match src/core/distro.c)        #
# ------------------------------------------------------------------ #

# Fedora: probe the mirrorlist service downward until a published
# release answers with its own name (rawhide fallback = not published).
uni_iso_fedora_latest() {
    v=55
    while [ "$v" -ge 20 ]; do
        body="$(curl -fsS -m 15 \
            "https://mirrors.fedoraproject.org/mirrorlist?repo=fedora-$v&arch=x86_64" \
            2>/dev/null | head -1 || true)"
        case "$body" in
            "# repo = fedora-$v "*)
                case "$body" in
                    *error:*) ;;               # invalid repo
                    *) echo "$v"; return 0 ;;  # published!
                esac
                ;;
        esac
        v=$((v - 1))
    done
    echo "ERROR: could not determine the latest Fedora release." >&2
    return 1
}

# Debian: parse the stable Release file.
uni_iso_debian_latest() {
    rel="$(curl -fsS -m 15 \
        https://deb.debian.org/debian/dists/stable/Release 2>/dev/null \
        | awk '/^Version:/ {print $2; exit}')"
    [ -n "$rel" ] || { echo "ERROR: could not determine Debian stable." >&2; return 1; }
    # major only: 13.8 -> 13
    echo "${rel%%.*}"
}

uni_iso_debian_codename() {
    case "$1" in
        13|trixie*)    echo trixie ;;
        12|bookworm*)  echo bookworm ;;
        11|bullseye*)  echo bullseye ;;
        *)             echo stable ;;
    esac
}

# ------------------------------------------------------------------ #
# ISO assembly (portable across xorriso/genisoimage)                  #
# ------------------------------------------------------------------ #

uni_iso_make_xorriso() {
    # $1 = iso dir, $2 = output file, $3 = volume id, $4 = efi image (opt)
    isodir="$1"; outfile="$2"; volid="$3"; efi="$4"

    efi_args=""
    if [ -n "$efi" ] && [ -f "$efi" ]; then
        efi_args="-eltorito-alt-boot -e $(basename "$efi") -no-emul-boot"
    fi

    if command -v xorriso >/dev/null 2>&1; then
        xorriso -as mkisofs \
            -iso-level 3 \
            -full-iso9660-filenames \
            -volid "$volid" \
            -eltorito-boot isolinux/isolinux.bin \
            -eltorito-catalog isolinux/boot.cat \
            -no-emul-boot -boot-load-size 4 -boot-info-table \
            $efi_args \
            -isohybrid-mbr /usr/lib/ISOLINUX/isohdpfx.bin \
            -output "$outfile" \
            "$isodir"
    elif command -v genisoimage >/dev/null 2>&1; then
        genisoimage \
            -iso-level 3 \
            -full-iso9660-filenames \
            -volid "$volid" \
            -eltorito-boot isolinux/isolinux.bin \
            -eltorito-catalog isolinux/boot.cat \
            -no-emul-boot -boot-load-size 4 -boot-info-table \
            $efi_args \
            -output "$outfile" \
            "$isodir"
    else
        echo "ERROR: xorriso or genisoimage is required." >&2
        exit 1
    fi
}

# ------------------------------------------------------------------ #
# Misc                                                                #
# ------------------------------------------------------------------ #

uni_iso_fetch() {
    # $1 url, $2 dest
    if command -v curl >/dev/null 2>&1; then
        curl -fSL --retry 3 -o "$2" "$1"
    else
        wget --tries=3 -O "$2" "$1"
    fi
}

uni_iso_sizeof() {
    du -h "$1" 2>/dev/null | cut -f1
}
