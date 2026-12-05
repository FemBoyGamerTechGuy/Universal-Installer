# Universal Linux Installer
# SPDX-License-Identifier: GPL-3.0-or-later
# Top-level Makefile: convenience wrapper around meson for local builds.

MESON ?= meson
BUILD_DIR ?= builddir

.PHONY: all clean distclean install test gui cli check-deps

all: $(BUILD_DIR)
	$(MESON) compile -C $(BUILD_DIR)

$(BUILD_DIR):
	$(MESON) setup $(BUILD_DIR)

gui: $(BUILD_DIR)
	$(MESON) compile -C $(BUILD_DIR) universal-installer

cli: $(BUILD_DIR)
	$(MESON) compile -C $(BUILD_DIR) uni-install

test: $(BUILD_DIR)
	$(MESON) test -C $(BUILD_DIR) --print-errorlogs

install: all
	$(MESON) install -C $(BUILD_DIR)

check-deps:
	@echo "Checking build dependencies..."
	@pkg-config --exists 'gtk4 >= 4.10' && echo "  gtk4       OK" || echo "  gtk4       MISSING (needed for GUI)"
	@pkg-config --exists glib-2.0 && echo "  glib-2.0   OK" || echo "  glib-2.0   MISSING"
	@command -v $(MESON) >/dev/null && echo "  meson      OK" || echo "  meson      MISSING"
	@command -v ninja >/dev/null && echo "  ninja      OK" || echo "  ninja      MISSING"

clean:
	rm -rf $(BUILD_DIR)

distclean: clean
