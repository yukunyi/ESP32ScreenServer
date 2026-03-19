<script setup>
import { onBeforeUnmount, onMounted, ref } from 'vue'
import AppHero from './components/AppHero.vue'
import DiagnosticsTab from './components/tabs/DiagnosticsTab.vue'
import FirmwareTab from './components/tabs/FirmwareTab.vue'
import ImagesTab from './components/tabs/ImagesTab.vue'
import OverviewTab from './components/tabs/OverviewTab.vue'
import PolicyTab from './components/tabs/PolicyTab.vue'
import SecurityTab from './components/tabs/SecurityTab.vue'
import UsersTab from './components/tabs/UsersTab.vue'
import { useMonitorConsole } from './composables/useMonitorConsole.js'
import { useUiI18n } from './composables/useUiI18n.js'

const activeTab = ref('overview')
const bootstrapped = ref(false)
const securityModalOpen = ref(false)
const monitor = useMonitorConsole()
const { t } = useUiI18n()

let statusTimer = 0

onMounted(async () => {
  await monitor.bootstrap()
  bootstrapped.value = true
  statusTimer = window.setInterval(() => {
    if (monitor.auth.required && !monitor.auth.authenticated) return
    monitor.refreshStatus()
    monitor.refreshLogs()
    monitor.refreshUsers({ background: true })
  }, 6000)
})

onBeforeUnmount(() => {
  if (statusTimer) window.clearInterval(statusTimer)
})
</script>

<template>
  <section v-if="!bootstrapped" class="auth-stage"></section>

  <section v-else-if="monitor.provisioningMode.value" class="auth-stage">
    <SecurityTab
      :busy="monitor.busy"
      :provisioning="true"
      :save-admin-security="monitor.saveAdminSecurity"
      :save-wifi-security="monitor.saveWifiSecurity"
      :security="monitor.security"
    />
  </section>

  <section v-else-if="monitor.auth.required && !monitor.auth.authenticated" class="auth-stage">
    <div class="auth-card">
      <h1 class="auth-title">{{ monitor.projectName.value }}</h1>
      <input
        id="admin-password"
        class="auth-input"
        v-model="monitor.adminPassword.value"
        type="password"
        autocomplete="current-password"
        :placeholder="t('auth.passwordPlaceholder')"
        @keydown.enter.prevent="monitor.loginAdmin()"
      />
      <div class="button-row">
        <button class="primary" type="button" :disabled="monitor.auth.checking" @click="monitor.loginAdmin()">
          {{ monitor.auth.checking ? t('auth.loggingIn') : t('auth.login') }}
        </button>
      </div>
      <div v-if="monitor.auth.message" class="auth-feedback">{{ monitor.auth.message }}</div>
    </div>
  </section>

  <div v-else class="shell">
    <div class="shell-inner">
      <AppHero
        :active-tab="activeTab"
        :auth-authenticated="monitor.auth.authenticated"
        :auth-required="monitor.auth.required"
        :format-age="monitor.formatAge"
        :format-ms="monitor.formatMs"
        :mode-label="monitor.modeLabel.value"
        :project-name="monitor.projectName.value"
        :status="monitor.status"
        :tabs="monitor.tabs.value"
        @change="activeTab = $event"
        @logout="monitor.logoutAdmin()"
        @open-security="securityModalOpen = true"
      />

      <main class="tab-stage">
        <OverviewTab
          v-if="activeTab === 'overview'"
          :busy="monitor.busy"
          :clear-current-image="monitor.clearCurrentImage"
          :format-age="monitor.formatAge"
          :format-boolean="monitor.formatBoolean"
          :format-bytes="monitor.formatBytes"
          :format-display-action="monitor.formatDisplayAction"
          :format-hz-x100="monitor.formatHzX100"
          :format-ms="monitor.formatMs"
          :format-power-save="monitor.formatPowerSave"
          :format-render-path="monitor.formatRenderPath"
          :format-source="monitor.formatSource"
          :format-throughput="monitor.formatThroughput"
          :mode-label="monitor.modeLabel.value"
          :mode-pill-class="monitor.modePillClass.value"
          :preview-url="monitor.previewUrl.value"
          :project-name="monitor.projectName.value"
          :refresh-all="monitor.refreshAll"
          :repaint-screen="monitor.repaintScreen"
          :status="monitor.status"
          :tcp-endpoint="monitor.tcpEndpoint.value"
        />

        <ImagesTab
          v-else-if="activeTab === 'images'"
          :busy="monitor.busy"
          :can-upload-image="monitor.canUploadImage.value"
          :clear-current-image="monitor.clearCurrentImage"
          :repaint-screen="monitor.repaintScreen"
          :run-self-test="monitor.runSelfTest"
          :select-image-file="monitor.selectImageFile"
          :selected-checks="monitor.selectedChecks.value"
          :selected-file-url="monitor.selectedFileUrl.value"
          :selected-summary="monitor.selectedSummary"
          :tcp-guide="monitor.tcpGuide.value"
          :tcp-endpoint="monitor.tcpEndpoint.value"
          :upload-guide="monitor.uploadGuide.value"
          :upload-endpoint="monitor.uploadEndpoint.value"
          :upload-token="monitor.uploadToken.value"
          :upload-image="monitor.uploadImage"
          @update:upload-token="monitor.uploadToken.value = $event"
        />

        <PolicyTab
          v-else-if="activeTab === 'settings'"
          :busy="monitor.busy"
          :config="monitor.config"
          :lower-priority-mode-label="monitor.lowerPriorityModeLabel.value"
          :save-config="monitor.saveConfig"
        />

        <UsersTab
          v-else-if="activeTab === 'users'"
          :busy="monitor.busy"
          :disconnect-tcp-session="monitor.disconnectTcpSession"
          :format-age="monitor.formatAge"
          :refresh-users="monitor.refreshUsers"
          :save-users="monitor.saveUsers"
          :sessions="monitor.sessions.value"
          :users="monitor.users.value"
        />

        <DiagnosticsTab
          v-else-if="activeTab === 'logs'"
          :clear-logs-action="monitor.clearLogsAction"
          :refresh-logs="monitor.refreshLogs"
          :runtime-message="monitor.runtimeMessage.value"
        />

        <FirmwareTab
          v-else
          :busy="monitor.busy"
          :reboot-device="monitor.rebootDevice"
          :upload-firmware="monitor.uploadFirmware"
        />
      </main>
    </div>

    <div v-if="securityModalOpen" class="modal-backdrop" @click.self="securityModalOpen = false">
      <section class="modal-card">
        <div class="card-head">
          <h2>{{ t('security.title') }}</h2>
          <div class="button-row">
            <button class="danger-button slim" type="button" @click="securityModalOpen = false">{{ t('common.close') }}</button>
          </div>
        </div>
        <SecurityTab
          :busy="monitor.busy"
          :save-admin-security="monitor.saveAdminSecurity"
          :save-wifi-security="monitor.saveWifiSecurity"
          :security="monitor.security"
        />
      </section>
    </div>

    <div v-if="monitor.toast.visible" :class="['copy-toast', monitor.toast.type]">
      {{ monitor.toast.message }}
    </div>
  </div>
</template>
