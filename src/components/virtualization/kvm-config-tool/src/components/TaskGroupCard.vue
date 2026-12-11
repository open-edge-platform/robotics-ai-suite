<!--
Copyright (C) 2026 Intel Corporation

SPDX-License-Identifier: Apache-2.0
-->

<script setup>
import { onMounted, ref, computed, watch, toRaw, nextTick } from 'vue';
import { useI18n } from '../i18n/index.js';
import { taskGroupTabs } from '../data/mockProfile.js';

const props = defineProps({
  cpuSelection: {
    type: Object,
    default: () => ({
      guest: [],
      robotics: [],
      realtime: []
    })
  },
  modelValue: {
    type: Object,
    default: () => ({})
  }
});

const emit = defineEmits(['update:modelValue', 'task-group-change', 'rules-saved']);
const { t } = useI18n();

const activeTab = ref(taskGroupTabs[0]?.key ?? 'guest');

function defaultFormForTab(tab) {
  return {
    admissionMode: 'allow-by-rule',
    matchType: 'exec-path',
    matchValue: '',
    targetSlice: tab.key === 'realtime' ? '' : `${tab.key}.slice`,
    applyToExistingProcesses: tab.key !== 'realtime',
    auditTag: `${tab.key}-admission`,
    notes: ''
  };
}

function buildInitialForms() {
  const result = {};
  for (const tab of taskGroupTabs) {
    result[tab.key] = {
      ...defaultFormForTab(tab),
      ...(props.modelValue?.[tab.key] || {})
    };
  }
  return result;
}

const forms = ref(buildInitialForms());

watch(
  () => props.modelValue,
  (next) => {
    for (const tab of taskGroupTabs) {
      forms.value[tab.key] = {
        ...defaultFormForTab(tab),
        ...(next?.[tab.key] || {})
      };
    }
  },
  { deep: true }
);

const currentTab = computed(() => taskGroupTabs.find((item) => item.key === activeTab.value) ?? taskGroupTabs[0]);
const isRealtimeTab = computed(() => activeTab.value === 'realtime');

const currentCpuset = computed(() => {
  const values = props.cpuSelection?.[activeTab.value] || [];
  return values.length ? values.join(',') : '-';
});

const currentForm = computed({
  get() {
    return forms.value[activeTab.value];
  },
  set(value) {
    forms.value[activeTab.value] = value;
  }
});

const ruleActionState = ref({
  loading: false,
  message: '',
  error: '',
  report: null,
  bulkMigration: null
});

// ── Task editor ──────────────────────────────────────────────────────────
const tasksByGroup = ref({ guest: [], robotics: [], realtime: [] });
const tasksLoading = ref(false);
// Tasks loaded from disk carry _persisted:true — their fields are read-only.
// Tasks added in the current session carry _persisted:false until Apply succeeds.

const showTaskEditor = computed(() =>
  currentForm.value.matchType === 'exec-path' && !isRealtimeTab.value
);

// Warn when guest and robotics share the same exec-path: they would read/write
// the same tasks.json, making task management for each group unreliable.
const duplicateMatchValue = computed(() => {
  const guestPath = forms.value.guest?.matchValue?.trim();
  const roboticsPath = forms.value.robotics?.matchValue?.trim();
  return guestPath && roboticsPath && guestPath === roboticsPath ? guestPath : null;
});

const currentTasks = computed(() => tasksByGroup.value[activeTab.value] || []);

function formatArgsForDisplay(args) {
  return (args || []).join('\n');
}

function parseArgsFromDisplay(text) {
  return String(text || '').split('\n').map(s => s.trim()).filter(Boolean);
}

function addTask() {
  if (!currentForm.value.matchValue?.trim()) return;
  tasksByGroup.value[activeTab.value] = [
    ...currentTasks.value,
    { name: '', exec: '', args: [], interpreter: '', _persisted: false }
  ];
}

// Strip internal _persisted flag before sending tasks to the backend.
function serializeTasks(tasks) {
  return (tasks || []).map(({ _persisted, ...rest }) => rest);
}

function removeTask(index) {
  const tasks = [...currentTasks.value];
  tasks.splice(index, 1);
  tasksByGroup.value[activeTab.value] = tasks;
}

function updateTaskField(index, field, value) {
  const tasks = currentTasks.value.map((t, i) =>
    i === index ? { ...t, [field]: value } : t
  );
  tasksByGroup.value[activeTab.value] = tasks;
}

function updateTaskArgs(index, text) {
  updateTaskField(index, 'args', parseArgsFromDisplay(text));
}

async function loadTasksForCurrentPath() {
  const execPath = currentForm.value.matchValue;
  if (!execPath || !showTaskEditor.value) return;
  tasksLoading.value = true;
  try {
    const res = await fetch(`/api/task-group/tasks?execPath=${encodeURIComponent(execPath)}`);
    if (res.ok) {
      const data = await res.json();
      // Mark every task loaded from disk as persisted (read-only fields).
      tasksByGroup.value[activeTab.value] = (data.tasks || []).map(t => ({ ...t, _persisted: true }));
    }
  } catch { /* ignore */ } finally {
    tasksLoading.value = false;
  }
}

watch(
  [activeTab, () => currentForm.value.matchValue],
  ([, newPath], [, oldPath]) => {
    // Only reload from disk when the matchValue actually changed.
    // A pure tab switch (same matchValue) must NOT reload — that would
    // overwrite any unsaved in-memory adds/deletes the user made.
    if (newPath !== oldPath) {
      loadTasksForCurrentPath();
    }
  }
);

watch(tasksByGroup, () => emitChange(), { deep: true });

function emitChange() {
  const payload = JSON.parse(JSON.stringify(toRaw(forms.value)));
  payload._tasks = JSON.parse(JSON.stringify(
    Object.fromEntries(
      Object.entries(toRaw(tasksByGroup.value)).map(([g, tasks]) => [g, serializeTasks(tasks)])
    )
  ));
  emit('update:modelValue', payload);
  emit('task-group-change', payload);
}

async function loadRulesFromBackend() {
  try {
    const response = await fetch('/api/task-group/rules');
    if (!response.ok) {
      throw new Error(`HTTP ${response.status}`);
    }
    const payload = await response.json();
    if (!payload.rules) {
      return;
    }

    for (const tab of taskGroupTabs) {
      forms.value[tab.key] = {
        ...defaultFormForTab(tab),
        ...(payload.rules[tab.key] || {})
      };
    }
    emitChange();
  } catch {
    // Ignore load failure and keep local defaults.
  }
}

async function saveRulesToBackend() {
  ruleActionState.value.loading = true;
  ruleActionState.value.error = '';
  try {
    const response = await fetch('/api/task-group/rules', {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify({ rules: forms.value })
    });
    const payload = await response.json().catch(() => ({}));
    if (!response.ok) {
      throw new Error(payload.error || `HTTP ${response.status}`);
    }

    if (payload.rules) {
      for (const tab of taskGroupTabs) {
        forms.value[tab.key] = {
          ...defaultFormForTab(tab),
          ...(payload.rules[tab.key] || {})
        };
      }
    }

    emitChange();
    emit('rules-saved');
    ruleActionState.value.message = t('taskGroup.messages.saved');
  } catch (error) {
    ruleActionState.value.error = t('taskGroup.messages.saveFailed', { msg: error instanceof Error ? error.message : String(error) });
  } finally {
    ruleActionState.value.loading = false;
  }
}

async function executeRules(mode) {
  ruleActionState.value.error = '';
  ruleActionState.value.message = '';
  ruleActionState.value.bulkMigration = null;

  // Guard: exec-path tabs that have tasks but no matchValue will fail on the backend.
  const badTabs = taskGroupTabs
    .filter(tab => tab.key !== 'realtime')
    .filter(tab => {
      const form = forms.value[tab.key];
      return form.matchType === 'exec-path'
        && !form.matchValue?.trim()
        && (tasksByGroup.value[tab.key] || []).length > 0;
    })
    .map(tab => tab.key);
  if (badTabs.length > 0) {
    ruleActionState.value.error = t('taskGroup.messages.matchValueRequired', { tabs: badTabs.join(', ') });
    return;
  }

  ruleActionState.value.loading = true;
  try {
    // Auto-save rules before dry-run or apply.
    const saveRes = await fetch('/api/task-group/rules', {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify({ rules: forms.value })
    });
    if (!saveRes.ok) {
      const savePayload = await saveRes.json().catch(() => ({}));
      throw new Error(savePayload.error || `HTTP ${saveRes.status}`);
    }
    const savePayload = await saveRes.json();
    if (savePayload.rules) {
      for (const tab of taskGroupTabs) {
        forms.value[tab.key] = { ...defaultFormForTab(tab), ...(savePayload.rules[tab.key] || {}) };
      }
    }
    emit('rules-saved');

    // Wait one tick so parent-provided cpuSelection reflects the latest CPU Topology edit.
    await nextTick();
    const cpuSelectionPayload = JSON.parse(JSON.stringify(toRaw(props.cpuSelection || {})));

    const response = await fetch('/api/task-group/apply', {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify({
        rules: forms.value,
        mode,
        cpuSelection: cpuSelectionPayload,
        tasksByGroup: Object.fromEntries(
          Object.entries(toRaw(tasksByGroup.value)).map(([g, tasks]) => [g, serializeTasks(tasks)])
        )
      })
    });
    if (!response.ok) {
      const payload = await response.json().catch(() => ({}));
      throw new Error(payload.error || `HTTP ${response.status}`);
    }
    const payload = await response.json();
    ruleActionState.value.report = payload;

    if (mode === 'apply') {
      ruleActionState.value.bulkMigration = null;
      ruleActionState.value.message = t('taskGroup.messages.saved');
      // The request carries tasks for every group, but the backend only writes
      // tasks.json for groups whose exec-path launcher succeeded. Mark exactly
      // those groups' tasks as persisted (read-only fields).
      for (const result of payload.results || []) {
        if (!result.launcher || result.launcherError) continue;
        tasksByGroup.value[result.group] = (tasksByGroup.value[result.group] || [])
          .map(task => ({ ...task, _persisted: true }));
      }
      emit('rules-saved');
    } else {
      ruleActionState.value.message = t('taskGroup.messages.dryRunDone');
    }

    emitChange();
  } catch (error) {
    ruleActionState.value.error = t('taskGroup.messages.execFailed', { msg: error instanceof Error ? error.message : String(error) });
  } finally {
    ruleActionState.value.loading = false;
  }
}


onMounted(() => {
  loadRulesFromBackend();
});
</script>

<template>
  <section class="panel task-group-panel">
    <div class="panel-heading">
      <h2>Task group</h2>
      <span>{{ t('taskGroup.panelSubtitle') }}</span>
    </div>

    <div class="task-group-tab-row">
      <button
        v-for="tab in taskGroupTabs"
        :key="tab.key"
        class="task-group-tab"
        :class="[tab.tone, { active: tab.key === activeTab }]"
        @click="activeTab = tab.key"
      >
        {{ tab.label }}
      </button>
    </div>

    <article class="hardware-section task-group-detail" :class="currentTab.tone">
      <div class="section-title-row">
        <h3>{{ currentTab.label }}</h3>
        <span class="status-pill">{{ t('taskGroup.admissionRulesBadge') }}</span>
      </div>
      <p class="task-group-summary">{{ t(currentTab.summary) }}</p>

      <div class="task-group-form-grid">
        <label class="vm-field">
          <span>{{ t('taskGroup.fields.cpuset') }}</span>
          <input class="vm-input" type="text" :value="currentCpuset" readonly />
        </label>

        <label class="vm-field">
          <span class="help-label">{{ t('taskGroup.fields.admissionMode') }} <span class="help-mark" :title="t('taskGroup.fieldHelp.admissionMode')">?</span></span>
          <select v-model="currentForm.admissionMode" class="vm-input" @change="emitChange">
            <option value="allow-by-rule">allow-by-rule</option>
          </select>
        </label>

        <label class="vm-field">
          <span class="help-label">{{ t('taskGroup.fields.matchType') }} <span class="help-mark" :title="t('taskGroup.fieldHelp.matchType')">?</span></span>
          <select v-model="currentForm.matchType" class="vm-input" @change="emitChange">
            <option value="exec-path">exec-path</option>
          </select>
        </label>

        <label class="vm-field">
          <span class="help-label">{{ t('taskGroup.fields.matchValue') }} <span class="help-mark" :title="t('taskGroup.fieldHelp.matchValue')">?</span></span>
          <input v-model="currentForm.matchValue" class="vm-input" type="text" :placeholder="t('taskGroup.fields.matchValuePlaceholder')" @input="emitChange" />
          <p v-if="duplicateMatchValue && !isRealtimeTab" class="vm-path-warn">
            {{ t('taskGroup.tasks.duplicateMatchValue', { path: duplicateMatchValue }) }}
          </p>
        </label>

        <label class="vm-field task-group-checkbox">
          <span>{{ t('taskGroup.fields.applyToExisting') }}</span>
          <input v-model="currentForm.applyToExistingProcesses" type="checkbox" @change="emitChange" />
        </label>

        <p v-if="isRealtimeTab" class="task-group-summary task-group-note">
          {{ t('taskGroup.realtimeNote') }}
        </p>

      </div>

      <label class="vm-field">
        <span>{{ t('taskGroup.fields.notes') }}</span>
        <textarea v-model="currentForm.notes" class="vm-input task-group-notes" :placeholder="t('taskGroup.fields.notesPlaceholder')" @input="emitChange" />
      </label>

      <!-- Task list editor — visible only when matchType is exec-path -->
      <template v-if="showTaskEditor">
        <div class="task-editor-header">
          <h4 class="task-editor-title">{{ t('taskGroup.tasks.title') }}</h4>
          <button class="secondary-button" :disabled="!currentForm.matchValue?.trim()" @click="addTask">{{ t('taskGroup.tasks.addTask') }}</button>
        </div>
        <p v-if="!currentForm.matchValue?.trim()" class="task-group-message error">{{ t('taskGroup.tasks.matchValueRequired') }}</p>
        <p class="task-group-summary">{{ t('taskGroup.tasks.hint') }}</p>

        <p v-if="tasksLoading" class="task-group-summary">{{ t('taskGroup.tasks.loading') }}</p>

        <div v-for="(task, index) in currentTasks" :key="index" class="task-item-card">
          <div class="section-title-row">
            <div class="task-item-title-row">
              <strong class="task-item-index">Task {{ index + 1 }}</strong>
              <span v-if="task._persisted" class="task-persisted-badge">{{ t('taskGroup.tasks.savedBadge') }}</span>
            </div>
            <button class="secondary-button" @click="removeTask(index)">{{ t('taskGroup.tasks.remove') }}</button>
          </div>
          <div class="vm-setting-main-form compact">
            <label class="vm-field">
              <span>{{ t('taskGroup.tasks.name') }}</span>
              <input
                class="vm-input"
                type="text"
                :value="task.name"
                placeholder="periodic_task"
                :disabled="task._persisted"
                @input="e => updateTaskField(index, 'name', e.target.value)"
              />
            </label>
            <label class="vm-field">
              <span>{{ t('taskGroup.tasks.exec') }}</span>
              <input
                class="vm-input"
                type="text"
                :value="task.exec"
                placeholder="./my_app"
                :disabled="task._persisted"
                @input="e => updateTaskField(index, 'exec', e.target.value)"
              />
            </label>
            <label class="vm-field">
              <span>{{ t('taskGroup.tasks.interpreter') }}</span>
              <select
                class="vm-input"
                :value="task.interpreter || ''"
                :disabled="task._persisted"
                @change="e => updateTaskField(index, 'interpreter', e.target.value)"
              >
                <option value="">{{ t('taskGroup.tasks.interpreterAuto') }}</option>
                <option value="bash">bash</option>
                <option value="python3">python3</option>
              </select>
            </label>
            <label class="vm-field">
              <span>{{ t('taskGroup.tasks.args') }}</span>
              <textarea
                class="vm-input task-args-input"
                :value="formatArgsForDisplay(task.args)"
                :placeholder="t('taskGroup.tasks.argsPlaceholder')"
                :disabled="task._persisted"
                rows="3"
                @input="e => updateTaskArgs(index, e.target.value)"
              />
            </label>
          </div>
        </div>

        <p v-if="currentTasks.length === 0 && !tasksLoading" class="cpu-empty">
          {{ t('taskGroup.tasks.empty') }}
        </p>
      </template>

      <div class="task-group-run-actions">
        <button class="secondary-button" :disabled="ruleActionState.loading" @click="executeRules('dry-run')">{{ t('taskGroup.buttons.dryRun') }}</button>
        <button class="primary-button" :disabled="ruleActionState.loading" @click="executeRules('apply')">{{ t('taskGroup.buttons.apply') }}</button>
      </div>

      <p v-if="ruleActionState.message" class="task-group-message success">{{ ruleActionState.message }}</p>
      <p v-if="ruleActionState.error" class="task-group-message error">{{ ruleActionState.error }}</p>

      <div v-if="ruleActionState.bulkMigration" class="yaml-preview task-group-report">
        <p style="margin:0 0 4px;font-weight:600;">{{ t('taskGroup.bulkMigration.title') }}</p>
        <template v-if="ruleActionState.bulkMigration.requiresRoot">
          <p style="margin:0 0 4px;color:var(--color-warn,#f59e0b);">{{ t('taskGroup.bulkMigration.rootWarning', { count: ruleActionState.bulkMigration.eligibleCount }) }}</p>
          <pre style="margin:4px 0;user-select:all;">sudo {{ ruleActionState.bulkMigration.scriptPath }}</pre>
        </template>
        <template v-else>
          <p style="margin:0 0 2px;">{{ t('taskGroup.bulkMigration.moved', { moved: ruleActionState.bulkMigration.movedCount }) }} &nbsp;|&nbsp; {{ t('taskGroup.bulkMigration.skipped', { skipped: ruleActionState.bulkMigration.skippedCount }) }} &nbsp;|&nbsp; {{ t('taskGroup.bulkMigration.failed', { failed: ruleActionState.bulkMigration.errorCount }) }}</p>
          <p v-if="ruleActionState.bulkMigration.scopePath" style="margin:2px 0;font-size:0.85em;opacity:0.7;">cgroup: {{ ruleActionState.bulkMigration.scopePath }}</p>
          <details v-if="ruleActionState.bulkMigration.errors?.length" style="margin-top:4px">
            <summary>{{ t('taskGroup.bulkMigration.errorsTitle', { count: ruleActionState.bulkMigration.errors.length }) }}</summary>
            <pre>{{ ruleActionState.bulkMigration.errors.map(p => `pid=${p.pid} ${p.name}: ${p.error}`).join('\n') }}</pre>
          </details>
        </template>
      </div>

      <div v-else-if="ruleActionState.report" class="yaml-preview task-group-report">
        <pre>{{ JSON.stringify(ruleActionState.report, null, 2) }}</pre>
      </div>

      <ul class="property-list task-group-rule-list">
        <li v-for="rule in currentTab.rules" :key="rule">{{ t(rule) }}</li>
      </ul>
    </article>
  </section>
</template>
