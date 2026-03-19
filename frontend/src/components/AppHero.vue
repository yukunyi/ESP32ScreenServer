<script setup>
import { useUiI18n } from '../composables/useUiI18n.js'

defineProps({
  activeTab: { type: String, required: true },
  authAuthenticated: { type: Boolean, required: true },
  authRequired: { type: Boolean, required: true },
  formatAge: { type: Function, required: true },
  formatMs: { type: Function, required: true },
  modeLabel: { type: String, required: true },
  projectName: { type: String, required: true },
  status: { type: Object, required: true },
  tabs: { type: Array, required: true }
})

const emit = defineEmits(['change', 'logout', 'open-security'])
const { locale, localeOptions, setLocale, t } = useUiI18n()
</script>

<template>
  <header class="hero">
    <div class="hero-bar">
      <div class="hero-brand">
        <span class="hero-kicker">{{ projectName.toUpperCase() }}</span>
        <strong>{{ t('hero.title') }}</strong>
      </div>

      <nav class="hero-tabs">
        <button
          v-for="tab in tabs"
          :key="tab.key"
          :class="['tab-button', { active: activeTab === tab.key }]"
          type="button"
          @click="emit('change', tab.key)"
        >
          {{ tab.title }}
        </button>
      </nav>
      <div class="hero-tools">
        <select class="token-input locale-select" :value="locale" @change="setLocale($event.target.value)">
          <option v-for="item in localeOptions" :key="item.value" :value="item.value">{{ item.label }}</option>
        </select>
        <button class="hero-link" type="button" @click="emit('open-security')">{{ t('hero.security') }}</button>
        <a class="hero-link solid" href="/api/image" target="_blank" rel="noopener">{{ t('hero.image') }}</a>
        <button
          v-if="authRequired && authAuthenticated"
          class="hero-link"
          type="button"
          @click="emit('logout')"
        >
          {{ t('hero.logout') }}
        </button>
      </div>
    </div>

    <div class="hero-metrics">
      <article class="metric">
        <span>{{ t('hero.ip') }}</span>
        <strong>{{ status.ip || t('hero.notConnected') }}</strong>
      </article>
      <article class="metric">
        <span>{{ t('hero.mode') }}</span>
        <strong>{{ modeLabel }}</strong>
      </article>
      <article class="metric">
        <span>{{ t('hero.lastFrame') }}</span>
        <strong>{{ status.perfFrameLastMs ? formatMs(status.perfFrameLastMs) : t('hero.noData') }}</strong>
      </article>
      <article class="metric">
        <span>{{ t('hero.tcpOnline') }}</span>
        <strong>{{ status.tcpOnlineClients || 0 }}</strong>
      </article>
      <article class="metric">
        <span>{{ t('hero.lastUpload') }}</span>
        <strong>{{ status.lastUploadAgeSec ? formatAge(status.lastUploadAgeSec) : t('hero.never') }}</strong>
      </article>
      <article class="metric">
        <span>{{ t('hero.uptime') }}</span>
        <strong>{{ status.uptimeSec ? formatAge(status.uptimeSec) : t('common.secondsShort', { value: 0 }) }}</strong>
      </article>
    </div>
  </header>
</template>
