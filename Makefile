PREFIX ?= $(HOME)/.local
BUILD_DIR ?= build
UDEV_RULES_DIR ?= $(shell if [ -d /usr/lib/udev/rules.d ]; then echo /usr/lib/udev/rules.d; elif [ -d /lib/udev/rules.d ]; then echo /lib/udev/rules.d; else echo /etc/udev/rules.d; fi)

.PHONY: all build test check install uninstall run clean

all: build

build:
	cmake -S . -B $(BUILD_DIR) -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_INSTALL_PREFIX=$(PREFIX)
	cmake --build $(BUILD_DIR)

test: build
	ctest --test-dir $(BUILD_DIR) --output-on-failure

check: test

run: build
	./$(BUILD_DIR)/perry --simulate

install: build
	cmake --install $(BUILD_DIR) --prefix "$(DESTDIR)$(PREFIX)"

install-udev:
	install -Dm644 data/60-perry-uinput.rules "$(DESTDIR)$(UDEV_RULES_DIR)/60-perry-uinput.rules"

uninstall:
	rm -f "$(DESTDIR)$(PREFIX)/bin/perry"
	rm -f "$(DESTDIR)$(PREFIX)/bin/perry-modctl"
	rm -f "$(DESTDIR)$(PREFIX)/bin/perry-inputd"
	rm -f "$(DESTDIR)$(PREFIX)/lib/libperry_sdk.so"
	rm -f "$(DESTDIR)$(PREFIX)/lib/libperry_ui.so"
	rm -rf "$(DESTDIR)$(PREFIX)/include/perry_sdk"
	rm -rf "$(DESTDIR)$(PREFIX)/include/perry_ui"
	rm -rf "$(DESTDIR)$(PREFIX)/lib/cmake/Perry"
	rm -f "$(DESTDIR)$(PREFIX)/share/applications/io.github.perry.Manager.desktop"
	rm -f "$(DESTDIR)$(PREFIX)/share/metainfo/io.github.perry.Manager.metainfo.xml"
	rm -f "$(DESTDIR)$(PREFIX)/share/icons/hicolor/scalable/apps/io.github.perry.Manager.svg"
	rm -f "$(DESTDIR)$(PREFIX)/lib/systemd/user/perry-input.service"
	rm -f "$(DESTDIR)$(PREFIX)/lib64/systemd/user/perry-input.service"

clean:
	rm -rf $(BUILD_DIR)
