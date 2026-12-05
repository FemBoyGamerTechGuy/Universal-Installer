/*
 * Universal Linux Installer — core unit tests
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Plain assert-based tests (no framework dependency). Run via meson
 * test or directly.
 */

#include "../src/core/disks.h"
#include "../src/core/distro.h"
#include "../src/core/packages.h"
#include "../src/core/uni-log.h"
#include "../src/core/uni-utils.h"

#include <glib.h>
#include <stdio.h>
#include <string.h>

static int tests_run = 0;
static int tests_failed = 0;

#define CHECK(cond, ...) do { \
    tests_run++; \
    if (!(cond)) { \
        tests_failed++; \
        printf("FAIL %s:%d: ", __FILE__, __LINE__); \
        printf(__VA_ARGS__); \
        printf("\n"); \
    } \
} while (0)

/* ------------------------------------------------------------------ */

static void test_username_validation(void)
{
    char *reason = NULL;

    /* Mixed case — THE feature. */
    CHECK(uni_username_valid("JohnDoe", &reason), "mixed case must be accepted");
    g_free(reason); reason = NULL;

    CHECK(uni_username_valid("Jane.Doe-99_X", &reason), "dots/digits/underscore/dash ok");
    g_free(reason); reason = NULL;

    CHECK(!uni_username_valid("", &reason), "empty rejected");
    g_free(reason); reason = NULL;

    CHECK(!uni_username_valid("9lead", &reason), "leading digit rejected");
    g_free(reason); reason = NULL;

    CHECK(!uni_username_valid("has space", &reason), "space rejected");
    g_free(reason); reason = NULL;

    CHECK(!uni_username_valid("way!bad", &reason), "special char rejected");
    g_free(reason); reason = NULL;

    char longname[40] = {0};
    memset(longname, 'a', 33);
    CHECK(!uni_username_valid(longname, &reason), ">32 chars rejected");
    g_free(reason); reason = NULL;

    CHECK(uni_username_valid("A", &reason), "single uppercase letter ok");
    g_free(reason); reason = NULL;
}

static void test_hostname_validation(void)
{
    char *reason = NULL;
    CHECK(uni_hostname_valid("fedora-desktop", &reason), "simple hostname ok");
    g_free(reason); reason = NULL;
    CHECK(!uni_hostname_valid("-bad", &reason), "leading dash rejected");
    g_free(reason); reason = NULL;
    CHECK(!uni_hostname_valid("bad-", &reason), "trailing dash rejected");
    g_free(reason); reason = NULL;
    CHECK(!uni_hostname_valid("under_score", &reason), "underscore rejected");
    g_free(reason); reason = NULL;
}

static void test_password_strength(void)
{
    CHECK(uni_password_strength("") == 0, "empty = 0");
    CHECK(uni_password_strength("a") < 3, "single char weak");
    CHECK(uni_password_strength("correct horse battery staple") >= 3,
          "long passphrase strong");
    CHECK(uni_password_strength("Abc123!!") >= 2, "mixed chars decent");
}

static void test_version_compare(void)
{
    CHECK(uni_version_cmp("6.12.14", "6.12.14") == 0, "equal versions");
    CHECK(uni_version_cmp("6.18", "6.9") > 0, "numeric not lexicographic");
    CHECK(uni_version_cmp("6.9", "6.18") < 0, "reverse numeric");
    CHECK(uni_version_cmp("340.108", "390.157") < 0, "nvidia order");
    CHECK(uni_version_cmp("2", "10") < 0, "single digits");
}

static void test_shell_escape(void)
{
    char *e = uni_shell_escape("John's PC");
    CHECK(strstr(e, "'\\''") != NULL, "quote escaped: %s", e);
    g_free(e);

    e = uni_shell_escape("plain");
    CHECK(strcmp(e, "'plain'") == 0, "plain wrapped: %s", e);
    g_free(e);
}

static void test_format_size(void)
{
    char *s = uni_format_size(1073741824ull);
    CHECK(strstr(s, "GiB") != NULL, "1 GiB detected: %s", s);
    g_free(s);

    /* 500 GiB in bytes: 500 * 1024^3 = 536870912000 */
    s = uni_format_size(500ull * 1024 * 1024 * 1024);
    CHECK(s && s[0] == '5' && strstr(s, "GiB") != NULL,
          "500 GiB formatted: %s", s);
    g_free(s);

    s = uni_format_size(900ull);
    CHECK(s && strstr(s, "B") != NULL && s[0] == '9', "bytes: %s", s);
    g_free(s);
}

static void test_distro_table(void)
{
    gsize n = 0;
    const UniDistro *all = uni_distro_all(&n);
    CHECK(n == UNI_DISTRO_COUNT, "table size matches enum");
    CHECK(strcmp(all[UNI_DISTRO_FEDORA].name, "Fedora") == 0, "fedora entry");
    CHECK(strcmp(all[UNI_DISTRO_DEBIAN].name, "Debian") == 0, "debian entry");
    CHECK(strcmp(all[UNI_DISTRO_ARCH].name, "Arch Linux") == 0, "arch entry");

    for (gsize i = 0; i < n; i++) {
        CHECK(all[i].logo_resource && *all[i].logo_resource,
              "distro %zu has logo resource", i);
        CHECK(all[i].accent_hex && *all[i].accent_hex,
              "distro %zu has accent colour", i);
    }

    CHECK(strcmp(uni_distro_get(UNI_DISTRO_DEBIAN)->package_tool, "apt") == 0,
          "debian uses apt");
    CHECK(uni_distro_get(UNI_DISTRO_NONE) != NULL, "invalid id falls back");
}

static void test_debian_codenames(void)
{
    CHECK(strcmp(uni_debian_codename("13"), "trixie") == 0, "13=trixie");
    CHECK(strcmp(uni_debian_codename("12"), "bookworm") == 0, "12=bookworm");
    CHECK(strcmp(uni_debian_codename("11"), "bullseye") == 0, "11=bullseye");
    CHECK(strcmp(uni_debian_codename(NULL), "stable") == 0, "NULL=stable");
    CHECK(strcmp(uni_debian_codename("99"), "stable") == 0, "unknown=stable");
}

static void test_package_sets(void)
{
    /* The headline promise: Fedora base ALWAYS has the NM plugins. */
    const char *const *base = uni_packages_base(UNI_DISTRO_FEDORA);
    bool has_wifi = false, has_bt = false, has_tui = false;
    for (gsize i = 0; base[i]; i++) {
        if (strcmp(base[i], "NetworkManager-wifi") == 0) has_wifi = true;
        if (strcmp(base[i], "NetworkManager-bluetooth") == 0) has_bt = true;
        if (strcmp(base[i], "NetworkManager-tui") == 0) has_tui = true;
    }
    CHECK(has_wifi, "fedora base includes NetworkManager-wifi");
    CHECK(has_bt, "fedora base includes NetworkManager-bluetooth");
    CHECK(has_tui, "fedora base includes NetworkManager-tui");

    /* Driver packages resolve for every driver on every distro. */
    for (gsize d = 0; d < UNI_DISTRO_COUNT; d++) {
        for (int k = UNI_DRV_GPU_OPEN; k < UNI_DRV_COUNT; k++) {
            char **pkgs = uni_driver_packages(k, d);
            CHECK(pkgs != NULL, "driver %d resolves on distro %zu", k, d);
            if (pkgs) {
                CHECK(pkgs[0] != NULL,
                      "driver %d has at least one package on distro %zu", k, d);
                g_strfreev(pkgs);
            }
        }
    }

    /* Driver catalog sanity. */
    gsize n = 0;
    UniDriverEntry *cat = uni_drivers_catalog(&n);
    CHECK(n >= 10, "catalog has plenty of entries (got %zu)", n);
    bool saw_340 = false, saw_latest = false, saw_intel = false;
    for (gsize i = 0; i < n; i++) {
        if (cat[i].kind == UNI_DRV_NVIDIA_340) saw_340 = true;
        if (cat[i].kind == UNI_DRV_NVIDIA) saw_latest = true;
        if (cat[i].kind == UNI_DRV_WIFI_INTEL) saw_intel = true;
    }
    CHECK(saw_340, "nvidia-340 in catalog");
    CHECK(saw_latest, "nvidia-latest in catalog");
    CHECK(saw_intel, "wifi-intel in catalog");
    uni_drivers_free(cat);
}

static void test_run_capture(void)
{
    const char *argv[] = {"echo", "hello", NULL};
    char *out = uni_run_capture(argv, NULL, NULL);
    CHECK(out && strcmp(out, "hello") == 0, "echo captured: '%s'",
          out ? out : "(null)");
    g_free(out);

    const char *argv2[] = {"printf", "multi\nline\n", NULL};
    out = uni_run_capture(argv2, NULL, NULL);
    CHECK(out && strcmp(out, "multi\nline") == 0, "multiline: '%s'",
          out ? out : "(null)");
    g_free(out);

    int status = -1;
    const char *argv3[] = {"sh", "-c", "exit 3", NULL};
    out = uni_run_capture(argv3, &status, NULL);
    CHECK(status == 3, "exit status propagated (got %d)", status);
    g_free(out);
}

static void test_recommended_swap(void)
{
    /* All inputs are KiB (as read from /proc/meminfo). */
    /* 4 GiB RAM, no hibernate → 2 GiB swap */
    CHECK(uni_recommended_swap_mib(4 * 1024 * 1024, false) == 2048, "4G→2G swap");
    /* 4 GiB RAM, hibernate → 8 GiB swap */
    CHECK(uni_recommended_swap_mib(4 * 1024 * 1024, true) == 8192, "4G hib→8G swap");
    /* 32 GiB RAM, no hibernate → 4 GiB swap */
    CHECK(uni_recommended_swap_mib(32 * 1024 * 1024, false) == 4096, "32G→4G swap");
    /* 1 GiB RAM → 1 GiB swap */
    CHECK(uni_recommended_swap_mib(1 * 1024 * 1024, false) == 1024, "1G→1G swap");
    /* 16 GiB + hibernate → RAM + 4G = 20480 MiB */
    CHECK(uni_recommended_swap_mib(16 * 1024 * 1024, true) == 20480,
          "16G hib→20G swap");
}

static void test_sfdisk_script(void)
{
    UniDisk disk = {0};
    disk.path = g_strdup("/dev/sda");
    UniDiskPlan plan = {0};
    plan.disk = &disk;
    plan.swap = true;
    plan.mount_root_fs = g_strdup("ext4");

    char *script = uni_disk_sfdisk_script(&plan, 600, true);
    CHECK(script != NULL, "script generated");
    if (script) {
        CHECK(strstr(script, "label: gpt") != NULL, "UEFI ⇒ GPT");
        CHECK(strstr(script, "type=uefi") != NULL, "has ESP");
        CHECK(strstr(script, "type=linux-swap") != NULL, "has swap");
        /* ESP size: 600 MiB = 1228800 sectors */
        CHECK(strstr(script, "size=1228800") != NULL, "ESP sized 600MiB");
    }
    g_free(script);

    /* BIOS without swap: MBR single root. */
    plan.swap = false;
    script = uni_disk_sfdisk_script(&plan, 0, false);
    if (script) {
        CHECK(strstr(script, "label: dos") != NULL, "BIOS ⇒ MBR");
        CHECK(strstr(script, "bootable") != NULL, "bootable flag");
        CHECK(strstr(script, "swap") == NULL, "no swap");
    }
    g_free(script);
    g_free(plan.mount_root_fs);
    g_free(disk.path);
}

int main(void)
{
    uni_log_init("/tmp/uni-tests.log");

    test_username_validation();
    test_hostname_validation();
    test_password_strength();
    test_version_compare();
    test_shell_escape();
    test_format_size();
    test_distro_table();
    test_debian_codenames();
    test_package_sets();
    test_run_capture();
    test_recommended_swap();
    test_sfdisk_script();

    printf("\n%d tests run, %d failed\n", tests_run, tests_failed);
    return tests_failed == 0 ? 0 : 1;
}
