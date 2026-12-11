// Copyright (C) 2026 Intel Corporation
//
// SPDX-License-Identifier: Apache-2.0

export const cpuBuckets = [
  { key: 'guest', label: 'Guest', cpus: [2, 3, 4, 5], tone: 'guest' },
  { key: 'robotics', label: 'Robotics', cpus: [6, 7], tone: 'robotics' },
  { key: 'realtime', label: 'Realtime', cpus: [8, 9, 10, 11], tone: 'realtime' }
];

export const validationItems = [
  { level: 'pass', title: 'profile.validation.cpu.title', detail: 'profile.validation.cpu.detail' },
  { level: 'warn', title: 'profile.validation.cat.title', detail: 'profile.validation.cat.detail' },
  { level: 'info', title: 'profile.validation.vm.title',  detail: 'profile.validation.vm.detail' }
];

export const executionPhases = [
  { code: 'A', name: 'profile.phases.A.name', summary: 'profile.phases.A.summary' },
  { code: 'B', name: 'profile.phases.B.name', summary: 'profile.phases.B.summary' },
  { code: 'C', name: 'profile.phases.C.name', summary: 'profile.phases.C.summary' },
  { code: 'D', name: 'profile.phases.D.name', summary: 'profile.phases.D.summary' },
  { code: 'E', name: 'profile.phases.E.name', summary: 'profile.phases.E.summary' },
  { code: 'F', name: 'profile.phases.F.name', summary: 'profile.phases.F.summary' }
];

export const centerCards = {
  host: {
    title: 'profile.centerCards.host.title',
    subtitle: 'profile.centerCards.host.subtitle',
    summaryTitle: 'profile.centerCards.host.summaryTitle',
    summary: 'profile.centerCards.host.summary',
    metrics: [
      { label: 'rebootPolicy', value: 'manual' },
      { label: 'backupDir', value: '/var/lib/kvmrt/backups' },
      { label: 'logDir', value: '/var/log/kvmrtctl/<txid>/' },
      { label: 'dryRun', value: 'false' }
    ],
    chips: ['TxLog', 'Backup', 'Audit', 'Rollback'],
    bullets: [
      'profile.centerCards.host.bullets.0',
      'profile.centerCards.host.bullets.1',
      'profile.centerCards.host.bullets.2'
    ]
  },
  taskGroup: {
    title: 'profile.centerCards.taskGroup.title',
    subtitle: 'profile.centerCards.taskGroup.subtitle',
    summaryTitle: 'profile.centerCards.taskGroup.summaryTitle',
    summary: 'profile.centerCards.taskGroup.summary',
    metrics: [
      { label: 'managed slices', value: 'guest.slice, robotics.slice' },
      { label: 'auto-managed', value: 'system.slice, user.slice' },
      { label: 'policy mode', value: 'group-specific admission' },
      { label: 'rollback', value: 'required' }
    ],
    chips: ['cpuset', 'cpuWeight', 'admission', 'audit'],
    bullets: [
      'profile.centerCards.taskGroup.bullets.0',
      'profile.centerCards.taskGroup.bullets.1',
      'profile.centerCards.taskGroup.bullets.2'
    ]
  },
  libvirt: {
    title: 'profile.centerCards.libvirt.title',
    subtitle: 'profile.centerCards.libvirt.subtitle',
    summaryTitle: 'profile.centerCards.libvirt.summaryTitle',
    summary: 'profile.centerCards.libvirt.summary',
    metrics: [
      { label: 'qemu example', value: 'qemu.sh.example' },
      { label: 'libvirt example', value: 'ubuntu24.04_example.xml' },
      { label: 'vm cpu source', value: 'guest group' }
    ],
    chips: ['qemu', 'libvirt', 'virtio-net', 'virtio-blk', 'ivshmem'],
    bullets: [
      'profile.centerCards.libvirt.bullets.0',
      'profile.centerCards.libvirt.bullets.1',
      'profile.centerCards.libvirt.bullets.2'
    ]
  },
};

export const navigationNodes = [
  { id: 'cpuTopology', label: 'CPU Topology', description: 'profile.navNodes.cpuTopology.description' },
  { id: 'taskGroup',   label: 'Task group',   description: 'profile.navNodes.taskGroup.description' },
  { id: 'libvirt',     label: 'VM setting',   description: 'profile.navNodes.libvirt.description' },
];

export const profileSections = {
  host: {
    title: 'profile.sections.host.title',
    summary: 'profile.sections.host.summary',
    metrics: [
      { label: 'rebootPolicy', value: 'manual' },
      { label: 'backupDir', value: '/var/lib/kvmrt/backups' },
      { label: 'audit logs', value: '/var/log/kvmrtctl/<txid>/' }
    ],
    bullets: [
      'profile.sections.host.bullets.0',
      'profile.sections.host.bullets.1',
      'profile.sections.host.bullets.2'
    ]
  },
  cpuTopology: {
    title: 'profile.sections.cpuTopology.title',
    summary: '',
    metrics: [
      { label: 'guest', value: '2-5' },
      { label: 'robotics', value: '6-7' },
      { label: 'realtime', value: '8-11' },
      { label: 'isolcpus', value: '8-11' },
      { label: 'rcu_nocbs', value: '8-11' },
      { label: 'irqaffinity', value: '2-5' }
    ],
    bullets: []
  },
  taskGroup: {
    title: 'profile.sections.taskGroup.title',
    summary: 'profile.sections.taskGroup.summary',
    metrics: [
      { label: 'system.slice', value: 'system services (all CPUs)' },
      { label: 'user.slice', value: 'user workloads (all - robotics)' },
      { label: 'guest.slice', value: 'guest/VM workloads' },
      { label: 'robotics.slice', value: 'latency-sensitive robotics' }
    ],
    bullets: []
  },
  libvirt: {
    title: 'profile.sections.libvirt.title',
    summary: 'profile.sections.libvirt.summary',
    metrics: [
      { label: 'domain', value: 'robot-vm-1' },
      { label: 'vcpu pin', value: '0->2, 1->3, 2->4, 3->5' },
      { label: 'emulator pin', value: '2-3' }
    ],
    bullets: [
      'profile.sections.libvirt.bullets.0',
      'profile.sections.libvirt.bullets.1',
      'profile.sections.libvirt.bullets.2'
    ]
  },
};

export const taskGroupTabs = [
  {
    key: 'guest',
    label: 'guest',
    tone: 'guest',
    summary: 'profile.taskGroupTabs.guest.summary',
    metrics: [
      { label: 'slice', value: 'guest.slice' },
      { label: 'cpuset', value: 'guest CPUs' },
      { label: 'migration', value: 'guest/VM workloads' }
    ],
    rules: [
      'profile.taskGroupTabs.guest.rules.0',
      'profile.taskGroupTabs.guest.rules.1',
      'profile.taskGroupTabs.guest.rules.2'
    ]
  },
  {
    key: 'robotics',
    label: 'robotics',
    tone: 'robotics',
    summary: 'profile.taskGroupTabs.robotics.summary',
    metrics: [
      { label: 'slice', value: 'robotics.slice' },
      { label: 'cpuset', value: 'robotics exclusive CPUs' },
      { label: 'migration', value: 'explicit allowlist' }
    ],
    rules: [
      'profile.taskGroupTabs.robotics.rules.0',
      'profile.taskGroupTabs.robotics.rules.1',
      'profile.taskGroupTabs.robotics.rules.2'
    ]
  },
  {
    key: 'realtime',
    label: 'realtime',
    tone: 'realtime',
    summary: 'profile.taskGroupTabs.realtime.summary',
    metrics: [
      { label: 'slice', value: 'realtime.slice' },
      { label: 'cpuset', value: 'realtime isolated CPUs' },
      { label: 'migration', value: 'manual approval required' }
    ],
    rules: [
      'profile.taskGroupTabs.realtime.rules.0',
      'profile.taskGroupTabs.realtime.rules.1',
      'profile.taskGroupTabs.realtime.rules.2'
    ]
  }
];

export const workspaceSummary = {
  name: 'KVM Robotics Configurator',
  description: 'profile.workspace.description',
  actions: ['Detect Hardware', 'Edit Profile', 'Generate', 'Plan', 'Apply', 'Verify', 'Rollback']
};
