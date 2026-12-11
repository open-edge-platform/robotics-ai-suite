# Copyright (C) 2026 Intel Corporation
#
# SPDX-License-Identifier: Apache-2.0

PACKAGE_NAME = kvm-config-tool
# The package version is defined by the top entry of debian/changelog.
VERSION     := $(shell sed -n '1s/^[^(]*(\([^)]*\)).*/\1/p' debian/changelog)
ARCH         = amd64
DEB_FILE     = $(PACKAGE_NAME)_$(VERSION)_$(ARCH).deb
OUTPUT_DIR   = output
INSTALL_DIR  = /usr/share/$(PACKAGE_NAME)

.PHONY: all build deb clean install uninstall

all: build

## Install npm dependencies and build the frontend
build:
	npm install && npm run build

## Build the Debian package with dpkg-buildpackage; results are placed in $(OUTPUT_DIR)/
## (needs dpkg-dev and debhelper, Node.js >= 20 and network access for npm ci)
deb:
	dpkg-buildpackage -b -us -uc
	mkdir -p $(OUTPUT_DIR)
	mv ../$(PACKAGE_NAME)_$(VERSION)_$(ARCH).deb \
	   ../$(PACKAGE_NAME)_$(VERSION)_$(ARCH).buildinfo \
	   ../$(PACKAGE_NAME)_$(VERSION)_$(ARCH).changes $(OUTPUT_DIR)/
	@echo ""
	@echo "Package built: $(OUTPUT_DIR)/$(DEB_FILE)"
	@echo "Install with:  sudo apt-get install -f ./$(OUTPUT_DIR)/$(DEB_FILE)"

## Install the built frontend and backend (run "make build" first).
## Used by dh_auto_install, which sets DESTDIR to the package staging directory.
install:
	@test -f _build/index.html || { echo "ERROR: _build/ not found; run 'make build' first." >&2; exit 1; }
	install -d $(DESTDIR)$(INSTALL_DIR)/_build $(DESTDIR)$(INSTALL_DIR)/server $(DESTDIR)/usr/bin
	cp -r _build/. $(DESTDIR)$(INSTALL_DIR)/_build/
	install -m 644 server/api.mjs server/index.mjs $(DESTDIR)$(INSTALL_DIR)/server/
	install -m 755 open_ui.py $(DESTDIR)$(INSTALL_DIR)/
	install -m 755 packaging/$(PACKAGE_NAME) $(DESTDIR)/usr/bin/$(PACKAGE_NAME)

## Uninstall (direct install only)
uninstall:
	rm -rf $(INSTALL_DIR)
	rm -f /usr/bin/$(PACKAGE_NAME)

## Remove build artifacts
clean:
	rm -rf _build node_modules $(OUTPUT_DIR)
	rm -rf debian/.debhelper debian/$(PACKAGE_NAME) debian/files \
	       debian/*.substvars debian/*.debhelper.log debian/debhelper-build-stamp
