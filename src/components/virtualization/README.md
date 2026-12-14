<!--
Copyright (C) 2026 Intel Corporation

SPDX-License-Identifier: Apache-2.0
-->

# Virtualization

Tools for running robotics and real-time workloads next to KVM virtual machines on one Intel® platform.

| Tool | Documentation | Description |
| ---- | ------------- | ----------- |
| [KVM Config Tool](kvm-config-tool) | [KVM Robotics Configurator](https://developer.robotics.intel.com/development-stack/components/virtualization/kvm_config_tool_guide/) | A web-based tool that partitions host CPUs into guest, robotics and realtime groups, generates kernel boot parameters, manages cgroup v2 task groups, and generates QEMU launch scripts and libvirt domain XML for guest VMs. |

## Build and Package

```bash
cd src/components/virtualization
make build           # npm install + build the KVM Config Tool frontend
make package         # build the Debian package into kvm-config-tool/output/
make license-check   # REUSE license compliance check (requires Docker)
```

See [kvm-config-tool/README.md](kvm-config-tool/README.md) for requirements, installation and usage.
