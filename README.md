# Universal Linux Installer

**One modern, slick GTK4 installer for every major Linux distribution.**
Fedora first — Debian and Arch supported through the same engine.

```
 Welcome ─→ Account ─→ Wi-Fi ─→ Storage ─→ Drivers ─→ Install
 (logos)   (mixed-    (pick a   (erase /   (NVIDIA 340 → latest,
            case OK!)  network)  btrfs)     Intel Wi-Fi, BT, nmtui)
```

A modern, distro-agnostic graphical installer with a plugin-style
driver system. Wi-Fi, Bluetooth and NVIDIA drivers work out of the box.
Starts with Fedora, built to support more.

## Why this exists

- **Wi-Fi out of the box.** A *minimal* Fedora install normally drops you
  into a console with no Wi-Fi plugin and no idea why. This installer
  treats `NetworkManager-wifi`, `NetworkManager-bluetooth` and
  `NetworkManager-tui` (yes — those are the real Fedora repo package
  names) as core packages, not afterthoughts. You pick your card's
  firmware on the Drivers page, and Wi-Fi works on first boot.
- **Mixed-case usernames.** Debian's `adduser` refuses names like
  `JohnDoe` and forces everything lowercase, even though `useradd` — and
  every login path: getty, SSH, sudo, display managers — handles them
  perfectly. We create accounts with `useradd` and keep your name
  exactly as you typed it, on every distro.
- **Latest stable, always.** The installer queries the distro's
  infrastructure at install time (Fedora mirror service, Debian
  `dists/stable`) and installs the current stable release — no baked-in
  version that rots.
- **Driver selection done right.** NVIDIA from the 340xx (GeForce 8–400
  era) through 390xx to the latest, AMD Vulkan extras, and per-vendor
  Wi-Fi firmware — with RPM Fusion wired up automatically where needed.
- **Slick GTK4 UI, X11 session.** Dark theme, distro accent colours,
  big friendly tiles with each distro's logo on the first screen.

## Building

```sh
meson setup build
ninja -C build            # universal-installer (GUI) + uni-install (CLI)
```

Dependencies: `gtk4 >= 4.10`, `glib-2.0`, `gio-2.0`, meson, ninja.
On Fedora: `sudo dnf install gtk4-devel meson gcc ninja-build`
On Debian: `sudo apt install libgtk-4-dev meson ninja-build gcc`
On Arch:   `sudo pacman -S gtk4 meson ninja gcc`

If GTK4 is missing the build still produces the CLI (`uni-install`).

## The GUI

```sh
sudo ./build/universal-installer
```

A six-page wizard:

1. **Welcome** — pick your distro from logo tiles (Fedora, Debian, Arch).
   The accent colour of the whole UI follows your choice.
2. **Account** — full name, username (**mixed case allowed & preserved**),
   hostname, password with a strength meter.
3. **Wi-Fi** — scans nearby networks, you pick yours and connect; no
   hardware probing, no guessing. Wired users can skip.
4. **Storage** — disk list with sizes/models, ext4 or btrfs, optional
   swap (auto-sized, hibernation-aware).
5. **Drivers** — GPU (open Mesa / NVIDIA latest / 390xx / 340xx / AMD
   extras), Wi-Fi firmware per vendor (Intel listed first), Bluetooth
   stack, nmtui tools. The always-installed NetworkManager plugins are
   shown as chips so you know Wi-Fi will work.
6. **Install** — live log stream, progress bar, cancel, reboot button.

## The CLI

```sh
sudo uni-install list-distros
sudo uni-install list-disks
sudo uni-install latest-release fedora        # → 45
sudo uni-install latest-release debian        # → 13 (trixie)

sudo uni-install install \
    --distro fedora \
    --disk /dev/sda \
    --username JohnDoe \
    --password 'correct horse' \
    --hostname fedora-desktop \
    --drivers wifi-intel,nvidia-latest
```

Everything the GUI does, scriptable. `--help` lists all options.

## Building the ISOs (on your own machine)

The `scripts/` directory builds bootable live ISOs that boot straight
into the installer. Each script is portable POSIX sh — run it from any
distro that has the bootstrap tool:

| Script | Runs on | Produces |
| --- | --- | --- |
| `scripts/uni-iso-fedora.sh` | any host with dnf, or podman/docker | `universal-installer-fedora-<ver>-x86_64.iso` |
| `scripts/uni-iso-debian.sh` | any host with debootstrap | `universal-installer-debian-<ver>-amd64.iso` |
| `scripts/uni-iso-arch.sh` | Arch hosts (pacstrap) | `universal-installer-arch-x86_64.iso` |

```sh
git clone https://github.com/FemBoyGamerTechGuy/Universal-Installer
cd Universal-Installer
sudo sh scripts/uni-iso-fedora.sh          # auto-detects latest stable
sudo sh scripts/uni-iso-fedora.sh 45       # or pin a release
```

The ISO boots (BIOS + UEFI) into a light Xfce/X11 session that
auto-starts the installer GUI with Wi-Fi already working in the live
environment. Write it with `dd`, Ventoy, Fedora Media Writer or Etcher.

## How installs work under the hood

| Distro | Bootstrap | Latest-stable check | Drivers |
| --- | --- | --- | --- |
| Fedora | `dnf --installroot --releasever=N` | Fedora mirrorlist probe | RPM Fusion auto-enable, akmod-nvidia (latest/390xx/340xx) |
| Debian | `debootstrap <stable-codename>` | `dists/stable/Release` Version | `firmware-*` vendor packages + non-free-firmware |
| Arch | `pacstrap` | rolling | repo packages; 340xx/390xx noted for AUR |

Post-install (users, locale, timezone, bootloader, driver hooks) runs
from `scripts/chroot-post.sh` — plain POSIX sh, distro-switched, so the
C engine stays identical across distros. Accounts are always created
with `useradd` (never `adduser`), which is what makes mixed-case names
work on Debian.

## Status

- **Fedora: first-class.** Full path (GUI + CLI + ISO builder) targets
  Fedora first, per the project goal.
- **Debian / Arch:** the engine, GUI and ISO scripts implement them
  end-to-end; they get refinement next.
- The kernel choice uses each distro's current binary kernel packages,
  which track the latest kernel.org stable releases closely.

## License

GPL-3.0-or-later. The distro logos in `data/logos/` are original
simplified geometric artwork generated by `scripts/gen_logos.py`, not
the official trademarked assets.
