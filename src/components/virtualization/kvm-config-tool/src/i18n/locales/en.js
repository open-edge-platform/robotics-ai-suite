// Copyright (C) 2026 Intel Corporation
//
// SPDX-License-Identifier: Apache-2.0

export default {
  appHeader: { langZh: '中文', langEn: 'EN' },
  welcome: {
    subtitle: 'Real-time configuration tool for KVM Robotics',
    featureCards: {
      template: { description: 'Generate a HostVmRealtimeProfile template and open the visual workspace.', action: 'Open Workspace' },
      import: { description: 'Open the file browser to select a YAML file and load it into the workspace.', action: 'Select YAML' }
    },
    milestones: [
      'Unified Host / cgroup / libvirt / VM Launch configuration model',
      'Plan / Apply / Verify / Rollback transactional execution flow',
      'Reserved entry points for hardware detection, rule engine, template rendering, and audit evidence'
    ],
    picker: {
      title: 'Select Target Host YAML File',
      currentDir: 'Current directory: ',
      btnHome: 'Home Directory',
      btnUp: 'Go Up',
      btnClose: 'Close',
      kindDir: 'DIR',
      kindYaml: 'YAML',
      emptyDir: 'No directories or YAML files available',
      loadingDir: 'Loading target host directory...'
    },
    errors: {
      loadDir: 'Failed to read target directory: {msg}',
      emptyYaml: 'The selected YAML file is empty.',
      importFailed: 'YAML import failed: {msg}'
    }
  },
  hardware: {
    title: 'Hardware Information',
    subtitle: 'Live CPU, memory, and disk data from this machine',
    loading: 'Detecting hardware...',
    cpu: {
      model: 'Model', vendor: 'Vendor', arch: 'Architecture',
      logicalCpus: 'Logical CPUs', physicalCores: 'Physical Cores', threadsPerCore: 'Threads/Core',
      unknown: 'Unknown', pCore: 'P-Core', eCore: 'E-Core', lpeCore: 'LPE-Core'
    },
    memory: { title: 'Memory', total: 'Total', available: 'Available' },
    disk: { title: 'Disk', transport: 'Transport', medium: 'Medium', state: 'State', hdd: 'HDD', ssd: 'SSD/NVMe', empty: 'No disk information available.' },
    detection: {
      cpuid: 'Hybrid core types detected via CPUID leaf 0x1A.',
      sysfs: 'Hybrid core types detected via sysfs core_type.',
      degraded: 'Could not identify core types via CPUID or sysfs; degraded to unknown.',
      error: 'Failed to read CPU topology; P/E/LPE information unavailable.'
    }
  },
  workspace: {
    title: 'Configuration Workspace',
    btnBack: 'Back to Welcome',
    btnViewConfig: 'View Config File',
    importNote: 'Loaded YAML file: {name}',
    dialog: {
      title: 'Configuration File',
      subtitle: 'Current selections exported as a saveable YAML config',
      hint: 'Review the config before saving to a folder or downloading.',
      btnChooseFolder: 'Choose Config Folder',
      btnSaveFolder: 'Save to Config Folder',
      btnDownload: 'Download File',
      btnClose: 'Close'
    },
    export: {
      noFolderPicker: 'Directory picker not supported in this browser. Use download instead.',
      folderSelected: 'Selected config folder: {name}',
      folderSelectFailed: 'Failed to select config folder: {msg}',
      savedToFolder: 'Saved to kvm-rt-profile.generated.yaml in config folder.',
      saveFailed: 'Save failed: {msg}',
      downloaded: 'Downloaded kvm-rt-profile.generated.yaml'
    },
    validation: {
      cpuConflict: 'CPU Assignment Conflict',
      cpuOk: 'CPU Assignment Rules Passed',
      cpuConflictDetail: 'Robotics/Realtime are exclusive groups. Conflicting CPU assignments found — please adjust.',
      cpuOkDetail: 'Housekeeping and Shared may overlap. Robotics/Realtime exclusivity satisfied.',
      cgroupMapped: 'cgroup Mapping Generated',
      cmdlineUpdated: 'Kernel Cmdline Updated',
      cgroupDetail: 'guest.slice={guest}; robotics.slice={ro}; user.slice=auto; system.slice=auto (same as user.slice)',
      cmdlineDetail: 'realtime={rt} -> isolcpus/rcu_nocbs synced.'
    },
    taskGroupBlocks: { guest: 'Guest Rules', robotics: 'Robotics Rules', realtime: 'Realtime Rules' },
    runtimeTables: { hwp: 'HWP Configuration', catSummary: 'CAT Configuration Summary', cat: 'CAT Configuration' }
  },
  cpuTopology: {
    loading: 'Loading CPU list...',
    loadError: 'Failed to load CPU list: {msg}',
    statusOk: 'Rules passed: Guest, Robotics, and Realtime are mutually exclusive',
    statusConflict: 'Conflict: CPU {cpus} blocked by exclusive group rule',
    cpuEmpty: 'No CPUs selected',
    removeHint: 'Click to remove',
    removeLabel: 'Remove',
    btnAdd: 'Add CPU',
    btnClose: 'Close',
    pickerSearch: 'Search CPU number or core type (P-core/E-core/LPE-core)',
    pickerEmpty: 'No CPUs available (all may be occupied or rule-blocked)',
    btnDryRun: 'RT Config Dry Run',
    btnApply: 'Apply RT Config',
    btnVerify: 'Verify RT Config',
    btnCloseResult: 'Close Result',
    coreP: 'P-core', coreE: 'E-core', coreLpe: 'LPE-core',
    groups: {
      guest: { help: 'Exclusive group — CPUs for guest.slice (VMs and general workloads). Cannot overlap with Robotics or Realtime.' },
      robotics: { help: 'Exclusive group — CPUs for robotics.slice (latency-sensitive workloads). Cannot overlap with Guest or Realtime.' },
      realtime: { help: 'Exclusive group — isolation cores configured via kernel cmdline (isolcpus/rcu_nocbs/nohz_full). Cannot overlap with Guest or Robotics.' }
    },
    runtime: {
      applied: 'Real-time configuration applied.',
      cmdlineWritten: 'Kernel cmdline written to boot config. Reboot to take effect.',
      cmdlineNoRoot: 'Kernel cmdline not written: backend lacks root privileges.',
      cmdlineNotWritten: 'Kernel cmdline not written: no supported bootloader config detected.',
      cmdlineError: 'Kernel cmdline write failed: {msg}',
      cmdlineUnavailable: 'Unable to read the current kernel cmdline (/proc/cmdline); Apply is disabled and no changes will be made.',
      verified: 'Real-time configuration verified.',
      dryRun: 'Real-time configuration dry run generated.',
      execFailed: 'Execution failed: {msg}'
    }
  },
  taskGroup: {
    panelSubtitle: 'Combine cgroup and Task Rules to define admission rules per CPU group',
    admissionRulesBadge: 'admission rules',
    fieldHelp: {
      admissionMode: 'Defines the admission policy for this group (e.g. allow by rule).',
      matchType: 'Defines how to match target tasks (e.g. by executable path).',
      matchValue: 'The value to match against — e.g. a service name or file path.'
    },
    fields: {
      cpuset: 'cpuset', admissionMode: 'admission mode', matchType: 'match type',
      matchValue: 'match value', applyToExisting: 'apply to existing processes', notes: 'notes',
      notesPlaceholder: 'Enter admission notes, rollback requirements, or audit remarks',
      matchValuePlaceholder: 'e.g. robot.service or /usr/bin/control-loop'
    },
    buttons: { save: 'Save Rules', dryRun: 'Dry Run', apply: 'Apply to System' },
    messages: {
      saved: 'Rules saved to target host.',
      saveFailed: 'Save failed: {msg}',
      execFailed: 'Execution failed: {msg}',
      dryRunDone: 'Dry run completed.',
      matchValueRequired: 'Match value is empty for {tabs}. Set an exec-path before applying.'
    },
    realtimeNote: 'Realtime tasks do not enter cgroup migration. The system records only admission rules and scheduling policy; tasks run on isolated cores.',
    tasks: {
      title: 'Tasks',
      hint: 'Define tasks to launch in this cgroup. Saved as tasks.json in the exec-path directory. Each task generates a persistent systemd service (auto-starts at boot).',
      loading: 'Loading tasks.json...',
      addTask: 'Add Task',
      matchValueRequired: 'Match value is required. Enter an exec-path before adding tasks.',
      savedBadge: 'saved',
      remove: 'Remove',
      name: 'Name',
      exec: 'Executable',
      interpreter: 'Interpreter',
      interpreterAuto: 'auto (direct exec)',
      args: 'Arguments (one per line)',
      argsPlaceholder: '--interval\n100\n--verbose',
      empty: 'No tasks defined. Add tasks above, or place executables in the exec-path directory (auto-detected as fallback).',
      duplicateMatchValue: 'Guest and Robotics are using the same exec-path "{path}". They share the same tasks.json — tasks cannot be managed independently for each group. Use different exec-path directories.'
    },
    bulkMigration: {
      title: 'Bulk migrate to user.slice',
      rootWarning: '⚠ Root required — migration script generated (~{count} processes eligible)',
      moved: 'Moved: {moved}', skipped: 'Skipped: {skipped}', failed: 'Failed: {failed}',
      errorsTitle: 'Migration errors ({count})'
    }
  },
  vmSetting: {
    panelSubtitle: 'Qemu script + libvirt XML + device config + validation',
    sections: { mainConfig: 'Main Configuration', hugepage: 'Hugepage Configuration', pcie: 'PCIe I/O Passthrough', virtualDevices: 'Virtual Devices' },
    fields: {
      vmName: 'VM Name', memory: 'Memory (MiB)', vmCpu: 'VM CPU (synced from guest)', ovmfPath: 'OVMF Firmware Path (CODE)', ovmfVarsPath: 'OVMF VARS Template Path',
      memoryHint: 'Total: {total}, Available: {avail}, Recommended max: {limit} MiB',
      hugepages1g: '1G Hugepage (pages)', hugepages2m: '2M Hugepage (pages)',
      hugepageHint: 'Hugepage total: {total} MiB (1G: {hg1g} pages, 2M: {hg2m} pages)',
      hugepageSummary: 'Auto-allocated 1G/2M hugepages based on VM memory ({mem} MiB)',
      pcieSelect: 'Select PCIe I/O device', devName: 'Device name', tapName: 'TAP interface',
      bridgeName: 'Bridge name', macAddr: 'MAC address', diskName: 'Disk device name', diskPath: 'Disk path',
      format: 'Format', sharedMemName: 'Shared memory name (/dev/shm/<em>name</em>)', sizeMiB: 'Size (MiB)',
      socketPath: 'Socket path', ivshmemServerPath: 'ivshmem-server path', listenAddr: 'Listen address', port: 'Port'
    },
    buttons: {
      addPcie: 'Add', removePcie: 'Remove',
      addNet: 'Add virtio-net', addBlk: 'Add virtio-blk', addIvshmem: 'Add ivshmem',
      addMonitor: 'Add Monitor', addConsole: 'Add Console', deleteDevice: 'Delete', generate: 'Generate Scripts',
      autoHugepage: 'Auto-allocate from memory'
    },
    status: {
      passed: 'All checks passed', hasWarning: 'Warnings present', pcieEmpty: 'No passthrough devices selected', devicesEmpty: 'No virtual devices added',
      hugepageMatch: 'Covers VM memory', hugepageLess: 'Insufficient capacity'
    },
    preview: {
      qemuTitle: 'Qemu Script', libvirtTitle: 'libvirt XML',
      copy: 'Copy', copied: 'Copied', copyFailed: 'Copy failed',
      qemuPlaceholder: 'Click "Generate Scripts" to preview the Qemu script.',
      libvirtPlaceholder: 'Click "Generate Scripts" to preview the libvirt XML.'
    },
    messages: {
      initial: 'Click "Generate Scripts" to validate the config and preview Qemu / libvirt output.',
      restored: 'Last config restored from disk. Click "Generate Scripts" to regenerate.',
      generatingWarn: 'Scripts generated (warnings present — review validation below). Saving...',
      generatingOk: 'Scripts generated and passed format, value, and platform limit checks. Saving...',
      savedWarn: 'Scripts saved (warnings present). Directory: {dir}',
      savedOk: 'Scripts saved and validated. Directory: {dir}',
      saveFailed: 'Scripts generated, but save failed: {msg}',
      loadError: 'Hardware read failed: {msg}',
      configCorrupted: 'vm_config.json is corrupted and cannot be parsed. Using default values. ({msg})',
      cmdlineGrubMissing: 'The CMDLINE grub file generated by CPU Topology does not exist. Operation blocked. Please generate realtime configuration in CPU Topology first!',
      cmdlineWrittenSuccess: 'Hugepage settings have been successfully written into CMDLINE (1G: {hg1g}, 2M: {hg2m}), effective after reboot.',
      savedWithCmdline: 'Scripts saved and hugepage settings successfully written to CMDLINE. Directory: {dir}',
      savedWithCmdlineWarn: 'Scripts saved (with warnings) and hugepage settings successfully written to CMDLINE. Directory: {dir}',
      libvirtQemuGroupFixed: 'Automatically added libvirt-qemu to group(s) [{groups}] and restarted libvirtd to fix file access permissions.',
      memlockFixed: 'VFIO passthrough detected: automatically set libvirtd LimitMEMLOCK=infinity and restarted to support large-memory DMA mapping.',
      apparmorFixed: 'iGPU passthrough detected: deployed AppArmor fix for hugepages memfd (AppArmor 4.0 blocks ftruncate on hugetlbfs root; see libvirt-qemu.d/10-qemu-override-lock-fix).',
      virtioNetBridgeRebootRequired: 'Virtio-net bridge configuration detected. A system reboot is required for the bridge settings to take effect.'
    },
    validation: {
      vmNameValid: 'VM name is valid', vmNameInvalid: 'VM name is invalid',
      vmNameValidDetail: '{name} conforms to naming rules.', vmNameInvalidDetail: 'Only letters, digits, underscores, dots, and hyphens are allowed.',
      fileNotFound: '{label} path does not exist on this host. The script will be generated, but the VM may fail to start.',
      vmNameEmpty: 'VM name cannot be empty.',
      blkPathEmpty: 'Disk image path for "{name}" is not set.',
      igpuAudioMissing: 'iGPU HD Audio not selected for passthrough',
      igpuAudioMissingDetail: 'iGPU VGA (00:02.0) and HD Audio (00:1f.3) share a D3 power domain. Passing through only the VGA device may cause power state conflicts and prevent the host display from recovering after the VM exits. Add 00:1f.3 to the passthrough list.',
      igpuGroupIncomplete: 'iGPU IOMMU group not fully selected for passthrough',
      igpuGroupIncompleteDetail: 'The following devices share the same IOMMU group as the iGPU and must be passed through together to avoid power state conflicts: {devices}. Add them to the passthrough list.',
      cpuSynced: 'CPU synced with guest group', cpuNotConfigured: 'Guest CPUs not configured',
      cpuSyncedDetail: 'VM CPU set: {cpuset}.', cpuNotConfiguredDetail: 'Please assign CPUs to the guest group in CPU Topology first.',
      memoryValid: 'Memory is valid', memoryOverLimit: 'Memory exceeds platform limit',
      memoryNoLimit: 'Cannot read platform memory limit', memoryInvalid: 'Memory input is invalid',
      memoryValidDetail: 'Memory {size} MiB, platform cap {limit} MiB.',
      memoryOverLimitDetail: 'Requested {size} MiB, platform cap is {limit} MiB.',
      memoryNoLimitDetail: 'Hardware detection failed — cannot verify memory against platform limit.',
      memoryInvalidDetail: 'Memory must be a positive integer in MiB.',
      hugepageValid: 'Hugepage configuration valid',
      hugepageValidDetail: 'Allocated {hg1g}x 1G + {hg2m}x 2M ({total} MiB total), covering VM memory ({mem} MiB).',
      hugepageLess: 'Hugepage capacity less than VM memory',
      hugepageLessDetail: 'Hugepage total {total} MiB is less than VM memory {mem} MiB.',
      hugepageZero: 'No hugepages allocated',
      hugepageZeroDetail: 'Hugepage page count is currently 0.',
      hugepageInsufficient: 'Insufficient free hugepages on host',
      hugepageInsufficientDetail: 'VM needs {need}x {size} hugepages but only {free} are currently free. The libvirt hook will allocate them on virsh start, but memory pressure may delay or prevent allocation.',
      pcieValid: 'PCIe passthrough is valid', pcieInvalid: 'PCIe passthrough is invalid',
      pcieValidDetail: '{devices}', pcieValidNoDevice: 'No passthrough devices selected.',
      pcieInvalidDetail: 'The following devices do not exist on this platform: {devices}',
      deviceTypeInvalid: 'Invalid virtual device type', deviceTypeInvalidDetail: '{type} is not an allowed device type.',
      netConfig: 'virtio-net config', netConfigOk: '{name}  tap={tap}  bridge={bridge}  mac={mac}',
      netNoBridge: '{name}: bridge name not set.',
      netBridgeNotFound: 'Bridge "{bridge}" not found on this host. Create it first or use an existing bridge.',
      blkConfig: 'virtio-blk config', blkConfigDetail: '{name} -> {path} ({format}, num-queues={queues}).',
      ivshmemConfig: 'ivshmem-doorbell config',
      ivshmemConfigOk: '{name}  {size} MiB  sock={sock}  vectors={vectors}',
      ivshmemSizeInvalid: 'ivshmem size must be a positive integer.',
      monitorConfig: 'Monitor config', monitorConfigOk: 'telnet {host}:{port}', monitorPortInvalid: 'Monitor port is invalid.',
      consoleConfig: 'Console config', consoleConfigDetail: '-serial mon:stdio (serial output to current terminal)'
    },
    romPathLabel: 'ROM file path (leave blank to omit romfile option)',
    igpuRomPlaceholder: 'ARL_MTL.rom (leave blank to omit)',
    monitorHint: 'Generates: -monitor telnet:{host}:{port},server,nowait',
    consoleHint: 'Generates: -serial mon:stdio (serial to terminal, also accepts QEMU monitor commands)'
  },
  validationPanel: { title: 'Validation & Execution Log', subtitle: 'Error prompts and execution feedback' },
  executionTimeline: { title: 'Execution Path', subtitle: 'Aligned with phases A–F in the design document' },
  resourceTree: { title: 'Resource Tree' },
  propertiesPanel: { title: 'Properties Panel' },
  profile: {
    workspace: { description: 'Real-time configuration tool for KVM Robotics' },
    validation: {
      cpu: { title: 'CPU Partition Validation Passed', detail: 'guest/robotics/realtime sets are mutually exclusive and within the available CPU range.' },
      cat: { title: 'CAT Capability Detection Required', detail: 'Current UI is a skeleton. Real implementation must verify resctrl and RDT capability before plan.' },
      vm: { title: 'VM Template Path Not Connected', detail: 'libvirt XML and qemu shell template interfaces are reserved for future generator/validator integration.' }
    },
    phases: {
      A: { name: 'Pre-check & Plan', summary: 'Load config, refresh hardware snapshot, run matching checks, produce change plan.' },
      B: { name: 'Transaction & Backup', summary: 'Create txid, back up grub, cmdline, resctrl, libvirt XML and system evidence.' },
      C: { name: 'Online Reversible Changes', summary: 'Render VM launch artifacts, apply cgroup/HWP/CAT, update libvirt or qemu artifacts.' },
      D: { name: 'Reboot-Required Changes', summary: 'Modify kernel cmdline, run grub update, mark reboot_required.' },
      E: { name: 'Task Assignment', summary: 'Migrate services and processes to target cgroups, restart critical tasks or VM as needed.' },
      F: { name: 'Verify & Wrap Up', summary: 'Validate CPU partition, cmdline, cgroup, pinning, and IRQ affinity. Output verification report.' }
    },
    centerCards: {
      host: {
        title: 'Host Baseline Config Card', subtitle: 'Transaction, backup, logging, and restart policy',
        summaryTitle: 'Host Execution Baseline',
        summary: 'This section holds host-side default behavior config. It can be extended into a real form for editing rebootPolicy, backupDir, log, and audit directories.',
        bullets: ['A txid must be created before apply, and grub, cmdline, resctrl, and libvirt XML must be backed up.', 'On failure, roll back in reverse order E → D → C; rollback steps must be idempotent.', 'This area can later be wired to a real host config editor and execution status display.']
      },
      taskGroup: {
        title: 'Task Group', subtitle: 'Manage cgroup and task admission rules per CPU group',
        summaryTitle: 'Group Admission & Task Assignment',
        summary: 'This section consolidates cgroup resource partitioning and task admission rules. Each CPU group has its own admission policy, migration actions, and audit requirements.',
        bullets: ['Each group defines its own admission rules, default target slice, and failure fallback.', 'applyToExistingProcesses requires explicit confirmation and audit logging when enabled.', 'Future: add task-hit simulation and live migration status here.']
      },
      libvirt: {
        title: 'VM Setting', subtitle: 'Qemu script, libvirt XML, virtio devices, and passthrough config.',
        summaryTitle: 'Unified Config', summary: 'This is the unified Qemu/libvirt configuration page.',
        bullets: ['Qemu and libvirt artifacts must pass format, value, and platform limit checks before generation.', 'VM CPUs must stay in sync with the guest group in CPU Topology.', 'Future: add more advanced Qemu/libvirt options here.']
      }
    },
    navNodes: {
      cpuTopology: { description: 'Three CPU resource groups: guest (guest.slice), robotics (robotics.slice), realtime (isolation via cmdline).' },
      taskGroup: { description: 'cgroup admission rules for guest.slice and robotics.slice; system.slice and user.slice are auto-managed.' },
      libvirt: { description: 'Qemu script, libvirt XML, virtio devices, and passthrough config.' }
    },
    sections: {
      host: {
        title: 'Host Baseline Config', summary: 'Describes transaction execution, logging, backup, and restart behavior.',
        bullets: ['plan/apply/verify/rollback share a single txid and checkpoint.', 'Each run must retain before/after evidence for grub, resctrl, and libvirt XML.', 'Both GUI and YAML mode ultimately produce the same HostVmRealtimeProfile.']
      },
      cpuTopology: { title: 'CPU Topology & Kernel Parameters', summary: '', bullets: [] },
      taskGroup: { title: 'Task Group', summary: 'Defines cgroup admission and task matching rules for guest.slice and robotics.slice. system.slice and user.slice CPU affinities are auto-managed.', bullets: [] },
      libvirt: {
        title: 'VM Setting', summary: 'Manages Qemu scripts, libvirt XML, virtual devices, and PCIe passthrough.',
        bullets: ['Check libvirt URI connectivity and validate rendered XML before apply.', 'Save old and new domain XML in the transaction; restore old version on failure.', 'Future: add VM list and pinning topology mapping here.']
      }
    },
    taskGroupTabs: {
      guest: {
        summary: 'The guest group (guest.slice) handles KVM guest vCPUs, VM workloads, and general user-space tasks.',
        rules: ['Allow KVM guest vCPUs, virtualization helper threads, and ordinary user-space workloads.', 'Guest CPUs are exclusive: they must not overlap with robotics or realtime CPUs.', 'Before saving, verify that VM pinning is consistent with the guest CPU set.']
      },
      robotics: {
        summary: 'Robot control, perception, and low-latency user-space services enter the robotics group with exclusive CPUs.',
        rules: ['Only admission-approved robotics services, containers, or exec paths may enter.', 'Robotics CPUs must not conflict with shared/realtime; migration failures must roll back.', 'Before saving, verify that target processes have the required capabilities and memory-lock policy.']
      },
      realtime: {
        summary: 'Strictest real-time tasks enter the realtime group and are linked to kernel isolcpus/rcu_nocbs/nohz_full.',
        rules: ['Only whitelisted RT services, control loops, and hard-RT threads may enter.', 'Realtime CPUs must be synced to isolcpus and rcu_nocbs and must not overlap guest or robotics CPUs.', 'Any RT admission failure must block saving and provide a clear audit reason.']
      }
    }
  }
}
