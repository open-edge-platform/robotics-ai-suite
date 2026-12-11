// Copyright (C) 2026 Intel Corporation
//
// SPDX-License-Identifier: Apache-2.0

export default {
  appHeader: { langZh: '中文', langEn: 'EN' },
  welcome: {
    subtitle: '面向 KVM for Robotics 的实时化配置工具',
    featureCards: {
      template: { description: '生成一份 HostVmRealtimeProfile 样板，进入可视化工作台继续编辑。', action: '进入工作台' },
      import: { description: '打开文件管理器选择 YAML 文件并载入工作台。', action: '选择 YAML' }
    },
    milestones: [
      '统一 Host / cgroup / libvirt / VM Launch 配置模型',
      'Plan / Apply / Verify / Rollback 事务式执行流',
      '硬件探测、规则引擎、模板渲染与审计证据预留入口'
    ],
    picker: {
      title: '选择目标机 YAML 文件',
      currentDir: '当前目录：',
      btnHome: '回到主目录',
      btnUp: '上一级',
      btnClose: '关闭',
      kindDir: '目录',
      kindYaml: 'YAML',
      emptyDir: '当前目录没有可用目录或 YAML 文件',
      loadingDir: '正在读取目标机目录...'
    },
    errors: {
      loadDir: '读取目标机目录失败: {msg}',
      emptyYaml: '选择的 YAML 文件内容为空。',
      importFailed: 'YAML 导入失败: {msg}'
    }
  },
  hardware: {
    title: '当前硬件信息',
    subtitle: '实时读取本机 CPU、内存和磁盘',
    loading: '正在探测本机硬件信息...',
    cpu: {
      model: '型号', vendor: '厂商', arch: '架构',
      logicalCpus: '逻辑 CPU', physicalCores: '物理核心', threadsPerCore: '线程/核',
      unknown: '未知', pCore: 'P 核', eCore: 'E 核', lpeCore: 'LPE 核'
    },
    memory: { title: '内存', total: '总内存', available: '可用内存' },
    disk: { title: '磁盘', transport: '传输', medium: '介质', state: '状态', hdd: 'HDD', ssd: 'SSD/NVMe', empty: '未读取到磁盘信息。' },
    detection: {
      cpuid: '已通过 CPUID leaf 0x1A 探测混合核心类型。',
      sysfs: '已通过 sysfs core_type 探测混合核心类型。',
      degraded: '当前环境未能通过 CPUID 或 sysfs 识别核心类型，已降级到 unknown。',
      error: '读取 CPU 拓扑失败，无法返回 P/E/LPE 信息。'
    }
  },
  workspace: {
    title: '统一配置工作台',
    btnBack: '返回欢迎页',
    btnViewConfig: '查看配置文件',
    importNote: '已载入 YAML 文件：{name}',
    dialog: {
      title: '配置文件内容',
      subtitle: '当前选择结果已整理为可保存的 YAML 配置',
      hint: '可先查看配置内容，再保存到配置文件夹或下载文件。',
      btnChooseFolder: '选择配置文件夹',
      btnSaveFolder: '保存到配置文件夹',
      btnDownload: '下载文件',
      btnClose: '关闭'
    },
    export: {
      noFolderPicker: '当前浏览器不支持目录选择，请使用下载保存。',
      folderSelected: '已选择配置文件夹: {name}',
      folderSelectFailed: '选择配置文件夹失败: {msg}',
      savedToFolder: '已保存到配置文件夹中的 kvm-rt-profile.generated.yaml',
      saveFailed: '保存失败: {msg}',
      downloaded: '已下载 kvm-rt-profile.generated.yaml'
    },
    validation: {
      cpuConflict: 'CPU 分配存在冲突',
      cpuOk: 'CPU 分配规则通过',
      cpuConflictDetail: 'Robotics/Realtime 为独占组，存在不符合独占规则的 CPU 分配，请调整。',
      cpuOkDetail: 'Housekeeping 与 Shared 可重叠，Robotics/Realtime 独占规则满足。',
      cgroupMapped: 'cgroup 映射已生成',
      cmdlineUpdated: 'Kernel cmdline 已更新',
      cgroupDetail: 'guest.slice={guest}; robotics.slice={ro}; user.slice=自动; system.slice=自动(同 user.slice)',
      cmdlineDetail: 'realtime={rt} -> isolcpus/rcu_nocbs/nohz_full 已同步。'
    },
    taskGroupBlocks: { guest: 'Guest 规则', robotics: 'Robotics 规则', realtime: 'Realtime 规则' },
    runtimeTables: { hwp: 'HWP 配置结果', catSummary: 'CAT 配置摘要', cat: 'CAT 配置结果' }
  },
  cpuTopology: {
    loading: '正在加载 CPU 列表...',
    loadError: 'CPU 列表读取失败: {msg}',
    statusOk: '规则通过: Guest/Robotics/Realtime 三组互相独占，不可重叠',
    statusConflict: '冲突: CPU {cpus} 被独占组规则阻断',
    cpuEmpty: '尚未选择 CPU',
    removeHint: '点击移除',
    removeLabel: '移除',
    btnAdd: '增加 CPU',
    btnClose: '关闭',
    pickerSearch: '搜索 CPU 编号或核心类型（P核/E核/LPE核）',
    pickerEmpty: '没有可添加的 CPU（可能都已被占用或不满足规则）',
    btnDryRun: '实时配置预检',
    btnApply: '执行实时配置',
    btnVerify: '验证实时配置',
    btnCloseResult: '关闭结果',
    coreP: 'P核', coreE: 'E核', coreLpe: 'LPE核',
    groups: {
      guest: { help: '独占组 — guest.slice（虚拟机与通用负载）使用的 CPU。不可与 Robotics 或 Realtime 重叠。' },
      robotics: { help: '独占组 — robotics.slice（低时延机器人负载）使用的 CPU。不可与 Guest 或 Realtime 重叠。' },
      realtime: { help: '独占组 — 通过 kernel cmdline（isolcpus/rcu_nocbs/nohz_full）配置的隔离核。不可与 Guest 或 Robotics 重叠。' }
    },
    runtime: {
      applied: '已执行实时配置。',
      cmdlineWritten: 'Kernel cmdline 已写入启动配置，重启后生效。',
      cmdlineNoRoot: 'Kernel cmdline 未写入：当前后端缺少 root 权限。',
      cmdlineNotWritten: 'Kernel cmdline 未写入：未检测到支持的启动器配置。',
      cmdlineError: 'Kernel cmdline 写入失败: {msg}',
      cmdlineUnavailable: '无法读取当前 kernel cmdline（/proc/cmdline），已禁用应用，不会做任何改动。',
      verified: '实时配置验证完成。',
      dryRun: '实时配置预检已生成。',
      execFailed: '执行失败: {msg}'
    }
  },
  taskGroup: {
    panelSubtitle: '合并 cgroup 与 Task Rules，按 CPU 组定义任务准入规则',
    admissionRulesBadge: 'admission rules',
    fieldHelp: {
      admissionMode: '定义该组的准入策略，例如白名单放行、按规则放行或默认拒绝。',
      matchType: '定义如何匹配目标任务，例如按 systemd service、可执行文件路径或命令行。',
      matchValue: '填写与 match type 对应的匹配值，例如 service 名、路径或用户组。'
    },
    fields: {
      cpuset: 'cpuset', admissionMode: 'admission mode', matchType: 'match type',
      matchValue: 'match value', applyToExisting: 'apply to existing processes', notes: 'notes',
      notesPlaceholder: '填写该组的准入说明、回退要求或审计备注',
      matchValuePlaceholder: '例如 robot.service 或 /usr/bin/control-loop'
    },
    buttons: { save: '保存规则', dryRun: '规则预检', apply: '执行到系统' },
    messages: {
      saved: '规则已保存到目标机。',
      saveFailed: '保存失败: {msg}',
      execFailed: '执行失败: {msg}',
      dryRunDone: '规则预检完成（dry-run）。',
      matchValueRequired: '{tabs} 的 match value 为空，请先填写 exec-path 再执行到系统。'
    },
    realtimeNote: 'realtime 任务不进入 cgroup 迁移，系统仅记录准入规则与调度策略，实际运行在隔离核上。',
    tasks: {
      title: '任务列表',
      hint: '定义在此 cgroup 中启动的任务，保存为 exec-path 目录下的 tasks.json。每个任务会生成对应的 systemd service，开机自动启动。',
      loading: '正在加载 tasks.json...',
      addTask: '添加任务',
      matchValueRequired: 'Match value 不能为空，请先填写 exec-path 再添加任务。',
      savedBadge: '已保存',
      remove: '删除',
      name: '名称',
      exec: '可执行文件',
      interpreter: '解释器',
      interpreterAuto: 'auto（直接执行）',
      args: '启动参数（每行一个）',
      argsPlaceholder: '--interval\n100\n--verbose',
      empty: '未定义任何任务。请添加任务，或在 exec-path 目录下放置可执行文件（自动扫描兜底）。',
      duplicateMatchValue: 'Guest 和 Robotics 使用了相同的 exec-path "{path}"，两者共享同一个 tasks.json，无法为每个 group 独立管理任务。请为它们设置不同的目录。'
    },
    bulkMigration: {
      title: '批量迁移到 user.slice',
      rootWarning: '⚠ 需要 root 权限，已生成迁移脚本（可迁移约 {count} 个进程）',
      moved: '已迁移：{moved} 个进程', skipped: '跳过：{skipped} 个', failed: '失败：{failed} 个',
      errorsTitle: '迁移失败（{count} 条）'
    }
  },
  vmSetting: {
    panelSubtitle: 'Qemu 脚本 + libvirt XML + 设备配置 + 合法性检查',
    sections: { mainConfig: '主配置', hugepage: 'Hugepage 配置', pcie: 'PCIe I/O passthrough', virtualDevices: '虚拟设备' },
    fields: {
      vmName: 'VM 名称', memory: '内存大小 (MiB)', vmCpu: 'VM CPU（同步 guest 组）', ovmfPath: 'OVMF 固件路径（CODE）', ovmfVarsPath: 'OVMF VARS 模板路径',
      memoryHint: '平台总内存：{total}，可用参考：{avail}，建议上限：{limit} MiB',
      hugepages1g: '1G Hugepage (页数)', hugepages2m: '2M Hugepage (页数)',
      hugepageHint: 'Hugepage 合计：{total} MiB（1G: {hg1g} 页，2M: {hg2m} 页）',
      hugepageSummary: '基于 VM 内存 ({mem} MiB) 自动分配 1G/2M Hugepage',
      pcieSelect: '请选择 PCIe I/O 设备', devName: '设备名', tapName: 'TAP 接口名',
      bridgeName: 'Bridge 名称', macAddr: 'MAC 地址', diskName: '磁盘设备名', diskPath: '磁盘路径',
      format: '格式', sharedMemName: '共享内存名（/dev/shm/<em>name</em>）', sizeMiB: '大小 (MiB)',
      socketPath: 'Socket 路径', ivshmemServerPath: 'ivshmem-server 路径', listenAddr: '监听地址', port: '端口'
    },
    buttons: {
      addPcie: '添加', removePcie: '移除',
      addNet: '添加 virtio-net', addBlk: '添加 virtio-blk', addIvshmem: '添加 ivshmem',
      addMonitor: '添加 Monitor', addConsole: '添加 Console', deleteDevice: '删除', generate: '生成脚本',
      autoHugepage: '根据内存自动分配'
    },
    status: {
      passed: '检查通过', hasWarning: '存在告警', pcieEmpty: '未选择 passthrough 设备', devicesEmpty: '尚未添加虚拟设备',
      hugepageMatch: '已覆盖 VM 内存', hugepageLess: '容量不足'
    },
    preview: {
      qemuTitle: 'Qemu 脚本', libvirtTitle: 'libvirt XML',
      copy: '复制', copied: '已复制', copyFailed: '复制失败',
      qemuPlaceholder: '点击"生成脚本"后预览 Qemu 脚本。',
      libvirtPlaceholder: '点击"生成脚本"后预览 libvirt XML。'
    },
    messages: {
      initial: '点击"生成脚本"检查配置合法性并输出 Qemu / libvirt 预览。',
      restored: '已从磁盘恢复上次配置。点击"生成脚本"重新生成并保存。',
      generatingWarn: '脚本已生成（存在告警项，请检查下方校验结果后再使用）。正在保存...',
      generatingOk: '脚本已生成，通过格式、值合法性和平台限制检查。正在保存...',
      savedWarn: '脚本已保存（存在告警项）。目录：{dir}',
      savedOk: '脚本已保存并通过检查。目录：{dir}',
      saveFailed: '脚本已生成，但保存失败：{msg}',
      loadError: '硬件读取失败: {msg}',
      configCorrupted: 'vm_config.json 文件已损坏，无法解析，已使用默认配置。（{msg}）',
      cmdlineGrubMissing: '未检测到 CPU Topology 栏生成的 CMDLINE grub 文件，已阻拦操作。请先在 CPU Topology 栏生成实时配置！',
      cmdlineWrittenSuccess: 'Hugepage 设置已成功写入 CMDLINE 中（1G: {hg1g} 页，2M: {hg2m} 页），重启后生效。',
      savedWithCmdline: '脚本已保存，且 Hugepage 设置已成功写入 CMDLINE 中。目录：{dir}',
      savedWithCmdlineWarn: '脚本已保存（存在告警项），且 Hugepage 设置已成功写入 CMDLINE 中。目录：{dir}',
      libvirtQemuGroupFixed: '已自动将 libvirt-qemu 加入 {groups} 组并重启 libvirtd，以解决文件访问权限问题。',
      memlockFixed: '检测到 VFIO 直通设备，已自动将 libvirtd 的 LimitMEMLOCK 设为 infinity 并重启，以支持大内存 DMA 映射。',
      apparmorFixed: '检测到 iGPU 直通，已部署 AppArmor 修复（AppArmor 4.0 拦截 hugetlbfs 根的 ftruncate；见 libvirt-qemu.d/10-qemu-override-lock-fix），解决 hugepages memfd Permission Denied 问题。',
      virtioNetBridgeRebootRequired: '检测到 Virtio-net 网桥配置，需要重启系统后网桥设置才会生效。'
    },
    validation: {
      vmNameValid: 'VM 名称合法', vmNameInvalid: 'VM 名称不合法',
      vmNameValidDetail: '{name} 符合命名规则。', vmNameInvalidDetail: '仅允许字母、数字、下划线、点和短横线。',
      fileNotFound: '{label} 路径在本机不存在，脚本正常生成，但启动 VM 时可能失败。',
      vmNameEmpty: 'VM 名称不能为空。',
      blkPathEmpty: '"{name}" 的磁盘镜像路径未设置。',
      igpuAudioMissing: '未选择 iGPU HD Audio 同时 passthrough',
      igpuAudioMissingDetail: 'iGPU VGA（00:02.0）与 HD Audio（00:1f.3）共享 D3 电源域，仅 passthrough VGA 会导致 host 电源状态冲突，VM 退出后桌面可能无法恢复。请将 00:1f.3 也加入 passthrough 列表。',
      igpuGroupIncomplete: 'iGPU IOMMU group 未完整选择',
      igpuGroupIncompleteDetail: '以下设备与 iGPU 属于同一 IOMMU group，必须一起 passthrough 以避免电源状态冲突：{devices}。请将它们加入 passthrough 列表。',
      cpuSynced: 'CPU 与 guest 组同步', cpuNotConfigured: 'guest CPU 未配置',
      cpuSyncedDetail: 'VM 使用 CPU: {cpuset}。', cpuNotConfiguredDetail: '请先在 CPU Topology 中为 guest 组选择 CPU。',
      memoryValid: '内存合法', memoryOverLimit: '内存超出物理平台限制',
      memoryNoLimit: '无法读取平台内存上限', memoryInvalid: '内存输入不合法',
      memoryValidDetail: '内存大小 {size} MiB，平台上限 {limit} MiB。',
      memoryOverLimitDetail: '当前填写 {size} MiB，平台允许上限为 {limit} MiB。',
      memoryNoLimitDetail: '硬件探测失败，无法判断内存是否超过物理平台限制。',
      memoryInvalidDetail: '内存必须是大于 0 的整数 MiB。',
      hugepageValid: 'Hugepage 配置有效',
      hugepageValidDetail: '分配 {hg1g} 个 1G + {hg2m} 个 2M，共 {total} MiB，满足 VM 内存 ({mem} MiB)。',
      hugepageLess: 'Hugepage 容量小于 VM 内存',
      hugepageLessDetail: 'Hugepage 合计 {total} MiB，小于 VM 内存 {mem} MiB，虚拟机可能无法完全从 Hugepage 分配内存。',
      hugepageZero: 'Hugepage 未分配',
      hugepageZeroDetail: '当前 Hugepage 页数为 0。',
      hugepageInsufficient: '系统空闲 Hugepage 不足',
      hugepageInsufficientDetail: 'VM 需要 {need} 个 {size} Hugepage，当前系统仅有 {free} 个空闲。libvirt hook 会在 virsh start 时自动分配，但内存压力过大时可能延迟或失败。',
      pcieValid: 'PCIe passthrough 合法', pcieInvalid: 'PCIe passthrough 非法',
      pcieValidDetail: '{devices}', pcieValidNoDevice: '未选择 passthrough 设备。',
      pcieInvalidDetail: '以下设备不存在于物理平台: {devices}',
      deviceTypeInvalid: '虚拟设备类型非法', deviceTypeInvalidDetail: '{type} 不在允许范围内。',
      netConfig: 'virtio-net 配置', netConfigOk: '{name}  tap={tap}  bridge={bridge}  mac={mac}',
      netNoBridge: '{name}: 未设置 bridge 名称。',
      netBridgeNotFound: '网桥 "{bridge}" 在本机不存在，请先创建该网桥或选择已有网桥。',
      blkConfig: 'virtio-blk 配置', blkConfigDetail: '{name} -> {path} ({format}, num-queues={queues})。',
      ivshmemConfig: 'ivshmem-doorbell 配置',
      ivshmemConfigOk: '{name}  {size} MiB  sock={sock}  vectors={vectors}',
      ivshmemSizeInvalid: 'ivshmem 大小必须是大于 0 的整数。',
      monitorConfig: 'Monitor 配置', monitorConfigOk: 'telnet {host}:{port}', monitorPortInvalid: 'Monitor 端口无效。',
      consoleConfig: 'Console 配置', consoleConfigDetail: '-serial mon:stdio（串口输出到当前终端）'
    },
    romPathLabel: 'ROM 文件路径（留空则不加 romfile 选项）',
    igpuRomPlaceholder: 'ARL_MTL.rom（留空则省略）',
    monitorHint: '生成：-monitor telnet:{host}:{port},server,nowait',
    consoleHint: '生成：-serial mon:stdio（串口输出到当前终端，同时可输入 QEMU monitor 命令）'
  },
  validationPanel: { title: '校验与执行日志', subtitle: '底部面板用于错误提示与执行反馈' },
  executionTimeline: { title: '执行路径', subtitle: '与设计文档中的阶段 A-F 对齐' },
  resourceTree: { title: '资源树' },
  propertiesPanel: { title: '属性面板' },
  profile: {
    workspace: { description: '面向 KVM for Robotics 的实时化配置工具' },
    validation: {
      cpu: { title: 'CPU 分区校验通过', detail: 'guest/robotics/realtime 三组互相独占，均在可用 CPU 范围内。' },
      cat: { title: 'CAT 依赖能力探测', detail: '当前界面为骨架版本，真实实现需在 plan 前核验 resctrl 与 RDT 能力。' },
      vm: { title: 'VM 模板路径待接入', detail: 'libvirt XML 与 qemu shell 模板接口已预留，后续可对接生成器与校验器。' }
    },
    phases: {
      A: { name: '预检与计划', summary: '加载配置、刷新硬件快照、执行匹配检查矩阵并产出变更计划。' },
      B: { name: '事务与备份', summary: '建立 txid，备份 grub、cmdline、resctrl、libvirt XML 与系统证据。' },
      C: { name: '在线可回滚项', summary: '渲染 VM 启动产物，应用 cgroup、HWP、CAT，并更新 libvirt 或 qemu 产物。' },
      D: { name: '需重启项', summary: '修改 kernel cmdline，执行 grub 更新并标记 reboot_required。' },
      E: { name: '任务归属调整', summary: '迁移服务与进程到目标 cgroup，并按策略重启关键任务或 VM。' },
      F: { name: '验证与收尾', summary: '校验 CPU 分区、cmdline、cgroup、pinning 与 IRQ 亲和，输出验证报告。' }
    },
    centerCards: {
      host: {
        title: 'Host 基线配置卡片', subtitle: '聚焦事务、备份、日志与重启策略',
        summaryTitle: 'Host 执行基线',
        summary: '这里承接 Host 侧的默认行为配置，后续可以扩展为实际表单，直接编辑 rebootPolicy、backupDir、日志与审计目录。',
        bullets: ['apply 前必须创建 txid，并备份 grub、cmdline、resctrl 和 libvirt XML。', '失败时按 E -> D -> C 的逆序回滚，且回滚步骤必须幂等。', '后续可在这里接入真实的 host 配置编辑器与执行状态。']
      },
      taskGroup: {
        title: 'Task group', subtitle: '按 CPU 组统一管理 cgroup 与任务准入规则',
        summaryTitle: '分组准入与任务归属',
        summary: '这里统一承接 cgroup 资源划分和任务准入规则，每个 CPU 组都有独立的准入策略、迁移动作和审计要求。',
        bullets: ['每个分组单独定义准入规则、默认目标 slice 和失败回退动作。', 'applyToExistingProcesses 开启时必须要求显式确认并记录审计。', '后续可在这里加入任务命中模拟和运行态迁移状态。']
      },
      libvirt: {
        title: 'VM setting', subtitle: 'Qemu 脚本、libvirt XML、virtio 设备与 passthrough 配置。',
        summaryTitle: '统一配置', summary: '这里是 Qemu/libvirt 统一配置页。',
        bullets: ['Qemu 与 libvirt 生成前必须做格式、输入值和平台限制检查。', 'VM 使用 CPU 必须与 CPU Topology 的 guest 组同步。', '后续可在这里接入更多 Qemu/libvirt 专属高级项。']
      }
    },
    navNodes: {
      cpuTopology: { description: '三类 CPU 资源组：guest（guest.slice）、robotics（robotics.slice）、realtime（cmdline 隔离）。' },
      taskGroup: { description: 'guest.slice 与 robotics.slice 的 cgroup 准入规则；system.slice 与 user.slice 自动管理。' },
      libvirt: { description: 'Qemu 脚本、libvirt XML、virtio 设备与 passthrough 配置。' }
    },
    sections: {
      host: {
        title: 'Host 基线配置', summary: '统一描述事务执行、日志、备份与重启行为。',
        bullets: ['plan/apply/verify/rollback 共用统一 txid 与 checkpoint。', '每次执行都需要保留 grub、resctrl、libvirt XML 的前后证据。', '图形界面与 YAML 模式最终都落到同一 HostVmRealtimeProfile。']
      },
      cpuTopology: { title: 'CPU Topology 与 Kernel 参数', summary: '', bullets: [] },
      taskGroup: { title: 'Task group', summary: '定义 guest.slice 和 robotics.slice 的 cgroup 准入与任务匹配规则。system.slice 和 user.slice 的 CPU 亲和性自动管理。', bullets: [] },
      libvirt: {
        title: 'VM setting', summary: '统一管理 Qemu 脚本、libvirt XML、虚拟设备和 PCIe passthrough。',
        bullets: ['apply 前要检查 libvirt URI 连通性，并验证渲染后的 XML。', '事务中需要保存新旧 domain XML，失败时恢复旧版本。', '后续可在这里接入 VM 列表和 pinning 拓扑映射。']
      }
    },
    taskGroupTabs: {
      guest: {
        summary: 'guest 组（guest.slice）承接 KVM 虚拟机 vCPU、VM 负载和通用用户态任务。',
        rules: ['允许 KVM guest vCPU、虚拟化辅助线程和普通用户态工作负载进入该组。', 'guest 组 CPU 独占：不得与 robotics 或 realtime 的 CPU 重叠。', '保存前应检查 VM pinning 与 guest CPU 集是否一致。']
      },
      robotics: {
        summary: '机器人控制、感知和低时延用户态服务进入 robotics 组，要求独占 CPU。',
        rules: ['仅允许经过准入审核的 robotics service、容器或执行路径进入该组。', 'robotics 组 CPU 不可与 shared/realtime 冲突，迁移失败时必须回退。', '保存前应校验目标进程是否具备所需 capability 与内存锁定策略。']
      },
      realtime: {
        summary: '最严格的实时任务进入 realtime 组，并与 kernel isolcpus/rcu_nocbs/nohz_full 联动。',
        rules: ['仅允许白名单中的 RT 服务、控制回路和硬实时线程进入该组。', 'realtime CPU 必须同步写入 isolcpus、rcu_nocbs、nohz_full，且不得与 guest 或 robotics CPU 重叠。', '任何 RT 准入失败都必须阻断保存，并给出明确审计原因。']
      }
    }
  }
}
