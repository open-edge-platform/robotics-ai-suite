# Copyright (C) 2026 Intel Corporation
#
# SPDX-License-Identifier: Apache-2.0

ROOT_DIR := $(shell dirname $(realpath $(firstword $(MAKEFILE_LIST))))
KVM_CONFIG_TOOL_DIR := $(ROOT_DIR)/kvm-config-tool

.DEFAULT_GOAL := help
.PHONY: help build package clean license-check

build:
	@# Help: Install npm dependencies and build the KVM Config Tool frontend
	$(MAKE) -C $(KVM_CONFIG_TOOL_DIR) build

package:
	@# Help: Build the KVM Config Tool Debian package (kvm-config-tool_*.deb)
	$(MAKE) -C $(KVM_CONFIG_TOOL_DIR) deb

clean:
	@# Help: Remove KVM Config Tool build artifacts
	$(MAKE) -C $(KVM_CONFIG_TOOL_DIR) clean

license-check:
	@# Help: Perform a REUSE license check using docker container https://hub.docker.com/r/fsfe/reuse
	docker run --rm --volume ${ROOT_DIR}:/data fsfe/reuse:5.0.2 lint

help:
	@# Help: Show this help message
	@printf "%-28s %s\n" "Target" "Description"
	@printf "%-28s %s\n" "------" "-----------"
	@grep -E '^[a-zA-Z0-9_%-]+:|^[[:space:]]+@# Help:' $(firstword $(MAKEFILE_LIST)) | \
	awk '\
		/^[a-zA-Z0-9_%-]+:/ { \
			target = $$1; \
			sub(":", "", target); \
		} \
		/^[[:space:]]+@# Help:/ { \
			if (target != "") { \
				help_line = $$0; \
				sub("^[[:space:]]+@# Help: ", "", help_line); \
				printf "%-28s %s\n", target, help_line; \
				target = ""; \
			} \
		}' | sort -k1,1
