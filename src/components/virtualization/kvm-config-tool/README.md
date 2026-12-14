<!--
Copyright (C) 2026 Intel Corporation

SPDX-License-Identifier: Apache-2.0
-->

# KVM Config Tool

A web-based graphical configuration tool for managing KVM virtualization with real-time constraints. Designed for robotics and latency-sensitive workloads on Intel® platforms, it provides a unified interface to configure CPU partitioning, kernel boot parameters, cgroup policies, real-time tuning, and VM resource allocation.

For a step-by-step walkthrough of the UI, see the [KVM Robotics Configurator guide](https://developer.robotics.intel.com/development-stack/components/virtualization/kvm_config_tool_guide/).

---

## Features

### CPU Topology Configuration
- Partition logical CPUs into three exclusive groups: **guest**, **robotics**, and **realtime**; `system.slice` and `user.slice` are auto-managed across remaining CPUs
- Automatically generate kernel boot parameters: `isolcpus`, `nohz_full`, `rcu_nocbs`, `irqaffinity`
- Update GRUB or systemd-boot configuration with generated parameters
- Visualize CPU topology including hybrid core types (P-cores, E-cores, Low-Power E-cores)
- Cache analysis for isolated cores (L2/L3)

### Task Group Management
- Define rules to automatically assign processes to Linux cgroup v2 slices
- Match processes by: executable path, systemd unit name, command-line pattern, user/group
- Apply rules to migrate matching processes into `guest.slice` or `robotics.slice` (realtime tasks run on kernel-isolated cores and do not use cgroup migration)
- Generate and deploy launcher scripts for exec-path mode

### Virtual Machine Management
- Configure vCPU pinning to CPUs from the **guest** group
- Allocate memory, disk, and network resources
- Generate QEMU launch scripts from templates
- Generate libvirt domain XML for VM management
- VM lifecycle management via libvirt

### Hardware Introspection
- Detect CPU model, socket/core/thread topology automatically
- Identify hybrid core types via CPUID
- Probe cache topology (L2/L3 ways and sizes)
- Read ACPI CPPC performance scaling capabilities
- Validate system prerequisites for real-time operation

---

## System Requirements

- **OS**: Ubuntu 22.04 or 24.04 (x86-64)
- **Kernel**: Linux 5.15+ (recommended 6.x for full RT features)
- **Node.js**: 18.x or later to run the tool; 20.x or later to build from source
- **npm**: 8.x or later (bundled with Node.js)

### Node.js

> **Ubuntu 22.04:** the stock `nodejs` package in the Ubuntu archive is **12.x**, which cannot run this tool. Do **not** use `sudo apt install nodejs npm` on 22.04 — install Node.js from NodeSource instead.

#### Ubuntu 22.04 (Jammy) — required

```bash
curl -fsSL https://deb.nodesource.com/setup_22.x | sudo -E bash -
sudo apt install -y nodejs      # npm is included; do not install the separate 'npm' package
node -v                         # should print v22.x
```

For offline machines, extract the official Linux x64 tarball from <https://nodejs.org/en/download> into `/usr/local` instead.

#### Ubuntu 24.04 (Noble)

The stock `nodejs` package (18.x) is enough to run the tool. Building from source requires Node.js 20 or later.

> The launcher picks the first Node.js >= 18 it finds (`PATH`, `/usr/local/bin`, `/usr/bin`, nvm). If none is found it prints the versions it detected and the install commands above.

### Runtime Dependencies

The tool opens its UI in an embedded WebKit2GTK window (same approach as ACRN Configurator). The required packages differ by OS version:

#### Ubuntu 24.04 (Noble)

```bash
sudo apt install python3-gi gir1.2-webkit2-4.1 gir1.2-gtk-3.0
```

| Package | Purpose |
|---------|---------|
| `python3-gi` | Python GObject introspection bindings |
| `gir1.2-webkit2-4.1` | WebKit2GTK 4.1 introspection data |
| `gir1.2-gtk-3.0` | GTK 3 introspection data |

#### Ubuntu 22.04 (Jammy)

```bash
sudo apt install python3-gi gir1.2-webkit2-4.0 gir1.2-gtk-3.0
```

| Package | Purpose |
|---------|---------|
| `python3-gi` | Python GObject introspection bindings |
| `gir1.2-webkit2-4.0` | WebKit2GTK 4.0 introspection data |
| `gir1.2-gtk-3.0` | GTK 3 introspection data |

> The launcher auto-detects the available version (4.1 → 4.0 fallback). If neither is installed it will print an error with the install command.

### Optional System Tools

| Tool | Purpose |
|------|---------|
| `cpuid` | Hybrid core type detection |
| `taskset` | CPU affinity management |
| `lscpu` | CPU topology probing |
| `numactl` | NUMA topology information |
| `virsh` / `libvirt` | VM management |
| `grub-mkconfig` | GRUB boot parameter update |

---

## Directory Structure

```
src/components/virtualization/kvm-config-tool/
├── src/                     # Vue 3 frontend source
│   ├── components/          # UI components (CpuTopologyCard, VMSettingCard, ...)
│   ├── pages/               # Application pages (WelcomePage, WorkspacePage)
│   └── i18n/                # Internationalization (English / Chinese)
├── server/
│   ├── api.mjs              # Node.js backend API (/api/*), no npm dependencies
│   └── index.mjs            # Production server: serves _build/ + API
├── index.html               # Application HTML template
├── vite.config.js           # Vite build/dev config (dev server mounts server/api.mjs)
├── package.json             # npm dependencies and scripts
├── debian/                  # Debian source package (control, rules, changelog, maintainer scripts)
├── packaging/               # Files installed by the package (kvm-config-tool launcher)
├── Makefile                 # Build, install and packaging targets
└── start_server.sh          # Quick server launcher
```

---

## Build Instructions

### Prerequisites

```bash
# Install Node.js 22 LTS from NodeSource (Ubuntu 22.04 / 24.04)
curl -fsSL https://deb.nodesource.com/setup_22.x | sudo -E bash -
sudo apt install -y nodejs

# Or via nvm
curl -o- https://raw.githubusercontent.com/nvm-sh/nvm/v0.39.0/install.sh | bash
nvm install 22 && nvm use 22
```

> Building requires Node.js 20 or later. On Ubuntu 22.04 do not use `apt install nodejs npm` from the Ubuntu archive (it installs 12.x). `sudo ./start_server.sh` resolves `node` through sudo's `secure_path`, so an nvm-only install is not visible there; use the NodeSource or `/usr/local` install for running as root.

### Run from Source

```bash
# Clone the repository
git clone https://github.com/open-edge-platform/robotics-ai-suite.git
cd robotics-ai-suite/src/components/virtualization/kvm-config-tool

# Install dependencies and build the frontend
npm install
npm run build

# Start the server (root required for system-level operations)
sudo ./start_server.sh
```

The application will be available at **http://localhost:4173**.

Alternatively, for development with hot-reload:
```bash
npm run dev
```

### Build the Frontend Only

```bash
npm run build
# Output is in _build/
```

### Build the Debian Package

The package is built with `dpkg-buildpackage` from the sources in `debian/`.
Install the build tools and make sure Node.js 20 or later is available (see
[Prerequisites](#prerequisites)); the build downloads the npm dependencies, so
it needs network access:

```bash
sudo apt-get install dpkg-dev debhelper

# Build the package (compiles the frontend, then runs dpkg-buildpackage)
make deb
```

The package is written to `output/kvm-config-tool_<version>_amd64.deb`. The
version is taken from the first entry of `debian/changelog`; add a new entry
there to release a new version.

The package contains only the built frontend (`_build/`) and the backend in
`server/`; `node_modules/` is used at build time only and is not shipped. At
runtime the tool needs Node.js 18 or later and no npm packages.

> `dpkg-buildpackage` cleans the source tree first, which removes `node_modules/`
> and `_build/`. Run `npm install` again before using `npm run dev`.

---

## Installation (from Debian Package)

Build the package as described in [Build the Debian Package](#build-the-debian-package), then install it with APT, which also installs its dependencies:

```bash
sudo apt-get install -f ./output/kvm-config-tool_*.deb
```

To launch the tool, run `sudo kvm-config-tool` (see [Starting the Tool](#starting-the-tool)). The application opens in an embedded WebKit2GTK window (no browser required).

---

## Usage

### Starting the Tool

```bash
# Installed via deb
sudo kvm-config-tool

# Or directly from source
sudo ./start_server.sh
# Then open http://localhost:4173 in a browser
```

Root privileges are required for system-level operations (kernel parameter modification, cgroup management).

### CPU Topology Configuration

1. Navigate to the **CPU Topology** tab
2. Review the detected CPU layout (cores, threads, hybrid types)
3. Assign CPUs to groups by entering CPU IDs:
   - **Guest**: VMs and general user-space workloads (`guest.slice`); sets `irqaffinity`
   - **Robotics**: Latency-sensitive robotics services (`robotics.slice`); exclusive, no overlap
   - **Realtime**: Strict real-time isolation via kernel cmdline (`isolcpus`, `rcu_nocbs`, `nohz_full`); no cgroup migration
4. Click **Plan** to preview generated kernel parameters (`isolcpus`, `nohz_full`, etc.)
5. Click **Apply** to write parameters to GRUB/systemd-boot
6. Reboot the system to activate the new CPU partitioning

### Task Group Rules

1. Navigate to the **Task Groups** tab
2. Click **Add Rule** to define a new process assignment rule
3. Configure the match criteria:
   - `exec-path`: Match by executable binary path
   - `unit`: Match systemd unit name
   - `cmdline`: Match command-line substring
   - `user` / `group`: Match by user or group ownership
4. Select the target cgroup slice (`guest.slice` or `robotics.slice`); realtime tasks are not migrated via cgroup
5. Click **Apply Rules** to migrate matching processes to their cgroups

### VM Configuration

1. Navigate to the **VM Settings** tab
2. Add a VM or import from an existing libvirt XML
3. Assign vCPUs from the **guest** CPU group (automatically synced from CPU Topology)
4. Configure memory, storage, and network
5. Generate the QEMU launch script or libvirt domain XML
6. Start the VM

---

## Security Notes

The backend server runs as root and listens on `0.0.0.0:4173` by default, so
it is reachable from other hosts on the network. The API has no
authentication; cross-origin browser requests are rejected, but any client that
can reach the port can call it. On shared or untrusted networks, bind the
server to the loopback interface:

```bash
sudo KVM_CONFIG_TOOL_HOST=127.0.0.1 node server/index.mjs
```

| Variable | Default | Description |
|----------|---------|-------------|
| `KVM_CONFIG_TOOL_HOST` | `0.0.0.0` | Listen address |
| `KVM_CONFIG_TOOL_PORT` | `4173` | Listen port |

---

## Contributing

See the Robotics AI Suite [contribution guidelines](../../../../CONTRIBUTING.md).

---

## License

Copyright 2026 Intel Corporation

Licensed under the Apache License, Version 2.0. See [LICENSES/Apache-2.0.txt](../LICENSES/Apache-2.0.txt) for the full license text.
