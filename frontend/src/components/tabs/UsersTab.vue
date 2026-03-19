<script setup>
import { computed, ref, watch } from 'vue'
import { useUiI18n } from '../../composables/useUiI18n.js'

const props = defineProps({
  busy: { type: Object, required: true },
  disconnectTcpSession: { type: Function, required: true },
  formatAge: { type: Function, required: true },
  refreshUsers: { type: Function, required: true },
  saveUsers: { type: Function, required: true },
  sessions: { type: Array, required: true },
  users: { type: Array, required: true }
})

function cloneUsers(items) {
  return items.map((item) => ({ ...item }))
}

const draftUsers = ref([])
const dirty = ref(false)
const { t } = useUiI18n()

function syncDraftUsers(items) {
  draftUsers.value = cloneUsers(items)
}

watch(
  () => props.users,
  (nextUsers) => {
    if (!dirty.value) syncDraftUsers(nextUsers)
  },
  { immediate: true }
)

const runtimeUsers = computed(() => {
  const map = new Map()
  props.users.forEach((user) => map.set(user.index, user))
  return map
})

function markDirty() {
  dirty.value = true
}

function discardChanges() {
  syncDraftUsers(props.users)
  dirty.value = false
}

async function handleSave() {
  const payload = cloneUsers(draftUsers.value)
  const ok = await props.saveUsers(payload)
  if (!ok) return
  dirty.value = false
  syncDraftUsers(payload)
}

function runtimeValue(index, key, fallback) {
  const value = runtimeUsers.value.get(index)?.[key]
  return value === undefined || value === null ? fallback : value
}
</script>

<template>
  <section class="panel-grid">
    <article class="card span-12">
      <div class="card-head">
        <h2>{{ t('users.title') }}</h2>
        <div class="button-row">
          <button class="ghost-button" type="button" @click="props.refreshUsers()">{{ t('common.refresh') }}</button>
          <button class="ghost-button" type="button" :disabled="props.busy.users || !dirty" @click="discardChanges">{{ t('users.discard') }}</button>
          <button class="primary" type="button" :disabled="props.busy.users || !dirty" @click="handleSave">{{ t('common.save') }}</button>
        </div>
      </div>
      <div v-if="dirty" class="inline-note">{{ t('users.dirtyHint') }}</div>
      <div class="table-wrap">
        <table class="table compact-table">
          <thead>
            <tr>
              <th>#</th>
              <th>{{ t('users.enabled') }}</th>
              <th>{{ t('users.name') }}</th>
              <th>{{ t('users.priority') }}</th>
              <th>{{ t('users.httpKey') }}</th>
              <th>{{ t('users.tcpKey') }}</th>
              <th>{{ t('users.online') }}</th>
              <th>{{ t('users.active') }}</th>
              <th>{{ t('users.recent') }}</th>
            </tr>
          </thead>
          <tbody>
            <tr v-for="user in draftUsers" :key="user.index">
              <td>{{ user.index + 1 }}</td>
              <td><input v-model="user.enabled" type="checkbox" @change="markDirty" /></td>
              <td><input v-model="user.name" type="text" maxlength="32" @input="markDirty" /></td>
              <td><input v-model.number="user.priority" type="number" min="0" max="255" @input="markDirty" /></td>
              <td><input v-model="user.httpKey" type="text" maxlength="128" autocomplete="off" @input="markDirty" /></td>
              <td><input v-model="user.tcpKey" type="text" maxlength="128" autocomplete="off" @input="markDirty" /></td>
              <td>{{ runtimeValue(user.index, 'online', false) ? runtimeValue(user.index, 'sessionCount', 0) : 0 }}</td>
              <td>{{ runtimeValue(user.index, 'active', false) ? t('users.activeYes') : '-' }}</td>
              <td>{{ runtimeValue(user.index, 'lastSeenAgeSec', 0) ? props.formatAge(runtimeValue(user.index, 'lastSeenAgeSec', 0)) : '-' }}</td>
            </tr>
          </tbody>
        </table>
      </div>
    </article>

    <article class="card span-12">
      <div class="card-head">
        <h2>{{ t('users.sessions') }}</h2>
      </div>
      <div class="table-wrap">
        <table class="table compact-table">
          <thead>
            <tr>
              <th>{{ t('users.session') }}</th>
              <th>{{ t('users.user') }}</th>
              <th>{{ t('users.priority') }}</th>
              <th>{{ t('users.ip') }}</th>
              <th>{{ t('users.stage') }}</th>
              <th>{{ t('users.pending') }}</th>
              <th>{{ t('users.frames') }}</th>
              <th>{{ t('users.discarded') }}</th>
              <th>{{ t('users.connected') }}</th>
              <th>{{ t('users.last') }}</th>
              <th>{{ t('users.active') }}</th>
              <th></th>
            </tr>
          </thead>
          <tbody>
            <tr v-if="!props.sessions.length">
              <td colspan="12">{{ t('users.noSessions') }}</td>
            </tr>
            <tr v-for="session in props.sessions" :key="session.sessionId">
              <td>{{ session.sessionId }}</td>
              <td>{{ session.userName }}</td>
              <td>{{ session.priority }}</td>
              <td>{{ session.ip }}</td>
              <td>{{ session.stage }}</td>
              <td>{{ session.pendingBytes }} / {{ session.payloadBytes }}</td>
              <td>{{ session.completedFrames }}</td>
              <td>{{ session.discardedFrames }}</td>
              <td>{{ session.connectedAgeSec ? props.formatAge(session.connectedAgeSec) : '-' }}</td>
              <td>{{ session.lastActivityAgeSec ? props.formatAge(session.lastActivityAgeSec) : '-' }}</td>
              <td>{{ session.active ? t('users.activeYes') : '-' }}</td>
              <td><button class="danger-button slim" type="button" @click="props.disconnectTcpSession(session.sessionId)">{{ t('common.disconnect') }}</button></td>
            </tr>
          </tbody>
        </table>
      </div>
    </article>
  </section>
</template>
