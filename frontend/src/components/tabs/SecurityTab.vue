<script setup>
import { useUiI18n } from '../../composables/useUiI18n.js'

defineProps({
  busy: { type: Object, required: true },
  provisioning: { type: Boolean, default: false },
  saveAdminSecurity: { type: Function, required: true },
  saveWifiSecurity: { type: Function, required: true },
  security: { type: Object, required: true }
})

const { t } = useUiI18n()
</script>

<template>
  <section :class="provisioning ? 'security-stack provisioning-stack' : 'security-stack'">
    <article class="card">
      <div class="card-head">
        <h2>{{ t('security.wifiTitle') }}</h2>
        <span class="pill">{{ security.wifiPasswordConfigured ? t('security.wifiConfigured') : t('security.wifiNotConfigured') }}</span>
      </div>
      <div class="form-grid compact">
        <label class="span-2">
          <span class="field-label" :title="t('security.wifiSsidHint')">{{ t('security.wifiSsid') }}</span>
          <input v-model="security.wifiSsid" type="text" maxlength="64" spellcheck="false" />
        </label>
        <label class="span-2">
          <span class="field-label" :title="t('security.hostnameHint')">{{ t('security.hostname') }}</span>
          <input v-model="security.wifiHostname" type="text" maxlength="32" spellcheck="false" />
        </label>
      </div>
      <div class="check-grid single-row">
        <label>
          <input v-model="security.wifiPasswordEdit" type="checkbox" />
          <span>{{ t('security.updateWifiPassword') }}</span>
        </label>
      </div>
      <div class="form-grid compact" :class="{ muted: !security.wifiPasswordEdit }">
        <label class="span-2">
          <span class="field-label" :title="t('security.updateWifiPasswordHint')">{{ t('security.wifiPassword') }}</span>
          <input v-model="security.wifiPassword" type="password" maxlength="64" spellcheck="false" :disabled="!security.wifiPasswordEdit" />
        </label>
        <label class="span-2">
          <span class="field-label" :title="t('security.confirmWifiPasswordHint')">{{ t('security.confirmWifiPassword') }}</span>
          <input
            v-model="security.wifiPasswordConfirm"
            type="password"
            maxlength="64"
            spellcheck="false"
            :disabled="!security.wifiPasswordEdit"
          />
        </label>
      </div>
      <div class="button-row">
        <button class="primary" type="button" :disabled="busy.security" @click="saveWifiSecurity">
          {{ busy.security ? t('common.saving') : provisioning ? t('security.saveAndConnect') : t('security.saveWifi') }}
        </button>
      </div>
    </article>

    <article class="card">
      <div class="card-head">
        <h2>{{ t('security.adminTitle') }}</h2>
        <span class="pill">{{ security.adminPasswordConfigured ? t('security.adminEnabled') : t('security.adminDisabled') }}</span>
      </div>
      <div class="check-grid single-row">
        <label>
          <input v-model="security.adminPasswordEdit" type="checkbox" />
          <span>{{ t('security.updateAdminPassword') }}</span>
        </label>
      </div>
      <div class="form-grid compact" :class="{ muted: !security.adminPasswordEdit }">
        <label class="span-2">
          <span class="field-label" :title="t('security.updateAdminPasswordHint')">{{ t('security.adminPassword') }}</span>
          <input v-model="security.adminPassword" type="password" maxlength="64" spellcheck="false" :disabled="!security.adminPasswordEdit" />
        </label>
        <label class="span-2">
          <span class="field-label" :title="t('security.confirmAdminPasswordHint')">{{ t('security.confirmAdminPassword') }}</span>
          <input
            v-model="security.adminPasswordConfirm"
            type="password"
            maxlength="64"
            spellcheck="false"
            :disabled="!security.adminPasswordEdit"
          />
        </label>
      </div>
      <div class="button-row">
        <button class="primary" type="button" :disabled="busy.security" @click="saveAdminSecurity">{{ t('security.saveAdmin') }}</button>
      </div>
    </article>
  </section>
</template>
