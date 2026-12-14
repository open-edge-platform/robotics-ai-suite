#!/bin/sh
# Copyright (C) 2026 Intel Corporation
#
# SPDX-License-Identifier: Apache-2.0

# Start the KVM Config Tool server.
# Requires root for system-level operations (cgroup, MSR, GRUB, etc.)

pkill -f "server/index.mjs" 2>/dev/null
sleep 1
cd "$(dirname "$0")" || exit 1
if [ ! -f _build/index.html ]; then
    echo "Frontend not built yet; run 'npm install && npm run build' first." >&2
    exit 1
fi
sudo node server/index.mjs &
