PREFIX ?= /usr/local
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
	./$(BUILD_DIR)/phantom-air-control --simulate

install: build
	cmake --install $(BUILD_DIR) --prefix "$(DESTDIR)$(PREFIX)"
	install -Dm644 data/60-phantom-air.rules "$(DESTDIR)$(UDEV_RULES_DIR)/60-phantom-air.rules"

uninstall:
	rm -f "$(DESTDIR)$(PREFIX)/bin/phantom-air-control"
	rm -f "$(DESTDIR)$(PREFIX)/bin/phantom-air-cli"
	rm -f "$(DESTDIR)$(PREFIX)/bin/phantom-air-inputd"
	rm -f "$(DESTDIR)$(PREFIX)/share/applications/io.github.phantomair.Control.desktop"
	rm -f "$(DESTDIR)$(PREFIX)/share/metainfo/io.github.phantomair.Control.metainfo.xml"
	rm -f "$(DESTDIR)$(PREFIX)/share/icons/hicolor/scalable/apps/io.github.phantomair.Control.svg"
	rm -rf "$(DESTDIR)$(PREFIX)/share/phantom-air-control"
	rm -f "$(DESTDIR)$(PREFIX)/lib/systemd/user/phantom-air-input.service"
	rm -f "$(DESTDIR)$(PREFIX)/lib64/systemd/user/phantom-air-input.service"
	rm -f /usr/lib/udev/rules.d/60-phantom-air.rules /lib/udev/rules.d/60-phantom-air.rules /etc/udev/rules.d/60-phantom-air.rules

clean:
	rm -rf $(BUILD_DIR)
