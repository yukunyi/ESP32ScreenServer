<script setup>
import { useUiI18n } from '../../composables/useUiI18n.js'

defineProps({
  busy: { type: Object, required: true },
  config: { type: Object, required: true },
  lowerPriorityModeLabel: { type: String, required: true },
  saveConfig: { type: Function, required: true }
})

const { t } = useUiI18n()

const wifiTxPowerOptions = [
  { value: 8, label: '2.0 dBm' },
  { value: 20, label: '5.0 dBm' },
  { value: 28, label: '7.0 dBm' },
  { value: 34, label: '8.5 dBm' },
  { value: 44, label: '11.0 dBm' },
  { value: 52, label: '13.0 dBm' },
  { value: 60, label: '15.0 dBm' },
  { value: 66, label: '16.5 dBm' },
  { value: 72, label: '18.0 dBm' },
  { value: 78, label: '19.5 dBm' },
  { value: 84, label: '21.0 dBm' }
]
</script>

<template>
  <section class="panel-grid">
    <article class="card span-8">
      <div class="card-head">
        <h2>{{ t('settings.title') }}</h2>
      </div>

      <div class="settings-stack">
        <section class="settings-group">
          <div class="settings-group-head">
            <h3>{{ t('settings.uploadSection') }}</h3>
          </div>
          <div class="form-grid compact">
            <label>
              <span class="field-label" :title="t('settings.maxUploadHint')">{{ t('settings.maxUploadKb') }}</span>
              <input v-model.number="config.maxUploadKb" type="number" min="64" max="8192" />
            </label>
            <label>
              <span class="field-label" :title="t('settings.maxWidthHint')">{{ t('settings.maxWidth') }}</span>
              <input v-model.number="config.maxImageWidth" type="number" min="800" max="8192" />
            </label>
            <label>
              <span class="field-label" :title="t('settings.maxHeightHint')">{{ t('settings.maxHeight') }}</span>
              <input v-model.number="config.maxImageHeight" type="number" min="480" max="8192" />
            </label>
            <label>
              <span class="field-label" :title="t('settings.maxPixelsHint')">{{ t('settings.maxPixels') }}</span>
              <input v-model.number="config.maxImagePixels" type="number" min="384000" max="67108864" />
            </label>
          </div>
        </section>

        <section class="settings-group">
          <div class="settings-group-head">
            <h3>{{ t('settings.wifiSection') }}</h3>
          </div>
          <div class="form-grid compact">
            <label>
              <span class="field-label" :title="t('settings.wifiPowerSaveHint')">{{ t('settings.wifiPowerSave') }}</span>
              <select v-model="config.wifiPowerSave">
                <option value="off">{{ t('common.off') }}</option>
                <option value="min_modem">{{ t('common.on') }}</option>
              </select>
            </label>
            <label>
              <span class="field-label" :title="t('settings.wifiTxPowerHint')">{{ t('settings.wifiTxPower') }}</span>
              <select v-model.number="config.wifiTxPowerQuarterDbm">
                <option v-for="item in wifiTxPowerOptions" :key="item.value" :value="item.value">{{ item.label }}</option>
              </select>
            </label>
          </div>
          <div class="check-grid">
            <label>
              <input v-model="config.wifiAutoReconnect" type="checkbox" />
              <span class="field-label" :title="t('settings.wifiAutoReconnectHint')">{{ t('settings.wifiAutoReconnect') }}</span>
            </label>
          </div>
        </section>

        <section class="settings-group">
          <div class="settings-group-head">
            <h3>{{ t('settings.displaySection') }}</h3>
          </div>
          <div class="form-grid compact">
            <label>
              <span class="field-label" :title="t('settings.backgroundColorHint')">{{ t('settings.backgroundColor') }}</span>
              <input v-model="config.backgroundColor" type="color" />
            </label>
          </div>
          <div class="check-grid">
            <label>
              <input v-model="config.clearBeforeDraw" type="checkbox" />
              <span class="field-label" :title="t('settings.clearBeforeDrawHint')">{{ t('settings.clearBeforeDraw') }}</span>
            </label>
          </div>
        </section>

        <section class="settings-group">
          <div class="settings-group-head">
            <h3>{{ t('settings.timeoutSection') }}</h3>
          </div>
          <div class="form-grid compact">
            <label>
              <span class="field-label" :title="t('settings.imageTimeoutHint')">{{ t('settings.imageTimeout') }}</span>
              <input v-model.number="config.imageTimeoutSec" type="number" min="0" max="86400" />
            </label>
            <label>
              <span class="field-label" :title="t('settings.standbyTimeoutHint')">{{ t('settings.standbyTimeout') }}</span>
              <input v-model.number="config.standbyTimeoutSec" type="number" min="0" max="86400" />
            </label>
            <label>
              <span class="field-label" :title="t('settings.standbyActionHint')">{{ t('settings.standbyAction') }}</span>
              <select v-model="config.standbyAction">
                <option value="dim">{{ t('settings.dim') }}</option>
                <option value="backlight_off">{{ t('settings.backlightOff') }}</option>
              </select>
            </label>
          </div>
          <div class="check-grid">
            <label>
              <input v-model="config.keepImageOnTimeout" type="checkbox" />
              <span class="field-label" :title="t('settings.keepImageOnTimeoutHint')">{{ t('settings.keepImageOnTimeout') }}</span>
            </label>
          </div>
        </section>

        <section class="settings-group">
          <div class="settings-group-head">
            <h3>{{ t('settings.tcpSection') }}</h3>
          </div>
          <div class="form-grid compact">
            <label>
              <span class="field-label" :title="t('settings.tcpPortHint')">{{ t('settings.tcpPort') }}</span>
              <input v-model.number="config.tcpStreamPort" type="number" min="1024" max="65535" />
            </label>
            <label>
              <span class="field-label" :title="t('settings.tcpIdleTimeoutHint')">{{ t('settings.tcpIdleTimeout') }}</span>
              <input v-model.number="config.tcpIdleTimeoutSec" type="number" min="5" max="3600" />
            </label>
          </div>
          <div class="check-grid">
            <label>
              <input v-model="config.tcpDiscardLowerPriorityFrames" type="checkbox" />
              <span class="field-label" :title="t('settings.discardLowerHint')">{{ t('settings.discardLower') }}</span>
            </label>
          </div>
        </section>

        <section class="settings-group">
          <div class="settings-group-head">
            <h3>{{ t('settings.validationSection') }}</h3>
          </div>
          <div class="check-grid">
            <label>
              <input v-model="config.requireJpegMime" type="checkbox" />
              <span class="field-label" :title="t('settings.requireJpegMimeHint')">{{ t('settings.requireJpegMime') }}</span>
            </label>
            <label>
              <input v-model="config.requireJpegExtension" type="checkbox" />
              <span class="field-label" :title="t('settings.requireJpegExtensionHint')">{{ t('settings.requireJpegExtension') }}</span>
            </label>
            <label>
              <input v-model="config.preserveImageOnError" type="checkbox" />
              <span class="field-label" :title="t('settings.preserveOnErrorHint')">{{ t('settings.preserveOnError') }}</span>
            </label>
          </div>
        </section>
      </div>

      <div class="button-row">
        <button class="primary" type="button" :disabled="busy.config" @click="saveConfig">{{ t('common.save') }}</button>
      </div>
    </article>

    <article class="card span-4">
      <div class="card-head">
        <h2>{{ t('settings.summary') }}</h2>
      </div>
      <div class="mini-grid">
        <div class="mini-card"><span>{{ t('settings.screen') }}</span><strong>800 x 480</strong></div>
        <div class="mini-card"><span>{{ t('settings.upload') }}</span><strong>{{ config.maxUploadKb }} KB</strong></div>
        <div class="mini-card"><span>{{ t('settings.imageLimit') }}</span><strong>{{ config.maxImageWidth }} x {{ config.maxImageHeight }}</strong></div>
        <div class="mini-card"><span>{{ t('settings.pixelLimit') }}</span><strong>{{ config.maxImagePixels }}</strong></div>
        <div class="mini-card"><span>{{ t('settings.wifiPowerSave') }}</span><strong>{{ t(`common.${config.wifiPowerSave || 'off'}`) }}</strong></div>
        <div class="mini-card"><span>{{ t('settings.wifiTxPower') }}</span><strong>{{ config.wifiTxPowerQuarterDbm || 78 }}</strong></div>
        <div class="mini-card"><span>{{ t('settings.autoReconnect') }}</span><strong>{{ config.wifiAutoReconnect ? t('common.on') : t('common.off') }}</strong></div>
        <div class="mini-card"><span>{{ t('settings.timeout') }}</span><strong>{{ t('common.secondsShort', { value: config.imageTimeoutSec || 0 }) }}</strong></div>
        <div class="mini-card"><span>{{ t('settings.standby') }}</span><strong>{{ t('common.secondsShort', { value: config.standbyTimeoutSec || 0 }) }}</strong></div>
        <div class="mini-card"><span>{{ t('settings.standbyActionShort') }}</span><strong>{{ t(`display.${config.standbyAction || 'dim'}`) }}</strong></div>
        <div class="mini-card"><span>{{ t('settings.tcpPort') }}</span><strong>{{ config.tcpStreamPort }}</strong></div>
        <div class="mini-card"><span>{{ t('settings.lowerPriority') }}</span><strong>{{ lowerPriorityModeLabel }}</strong></div>
      </div>
    </article>
  </section>
</template>
