<script setup>
import { useUiI18n } from '../../composables/useUiI18n.js'

defineProps({
  busy: { type: Object, required: true },
  clearCurrentImage: { type: Function, required: true },
  formatAge: { type: Function, required: true },
  formatBoolean: { type: Function, required: true },
  formatBytes: { type: Function, required: true },
  formatDisplayAction: { type: Function, required: true },
  formatHzX100: { type: Function, required: true },
  formatMs: { type: Function, required: true },
  formatPowerSave: { type: Function, required: true },
  formatRenderPath: { type: Function, required: true },
  formatSource: { type: Function, required: true },
  formatThroughput: { type: Function, required: true },
  modeLabel: { type: String, required: true },
  modePillClass: { type: String, required: true },
  previewUrl: { type: String, required: true },
  projectName: { type: String, required: true },
  refreshAll: { type: Function, required: true },
  repaintScreen: { type: Function, required: true },
  status: { type: Object, required: true },
  tcpEndpoint: { type: String, required: true }
})

const { t } = useUiI18n()
</script>

<template>
  <section class="panel-grid">
    <article class="card span-5">
      <div class="card-head">
        <h2>{{ t('overview.realtime') }}</h2>
        <span :class="modePillClass">{{ modeLabel }}</span>
      </div>
      <dl class="status-grid">
        <dt>{{ t('overview.wifi') }}</dt><dd>{{ status.wifiConnected ? t('common.connected') : t('common.disconnected') }}</dd>
        <dt>{{ t('overview.hostname') }}</dt><dd>{{ status.hostname || projectName }}</dd>
        <dt>{{ t('overview.powerSave') }}</dt><dd>{{ formatPowerSave(status.wifiPowerSave) }}</dd>
        <dt>{{ t('overview.txPower') }}</dt><dd>{{ status.wifiTxPowerText || '-' }}</dd>
        <dt>{{ t('overview.autoReconnect') }}</dt><dd>{{ formatBoolean(status.wifiAutoReconnect) }}</dd>
        <dt>{{ t('overview.status') }}</dt><dd>{{ status.status }}</dd>
        <dt>{{ t('overview.lastError') }}</dt><dd>{{ status.lastError || t('common.none') }}</dd>
        <dt>{{ t('overview.lastHint') }}</dt><dd>{{ status.lastHint || t('common.none') }}</dd>
        <dt>{{ t('overview.currentImage') }}</dt><dd>{{ status.imagePresent ? `${status.imageWidth}x${status.imageHeight} / ${formatBytes(status.imageBytes)}` : t('common.none') }}</dd>
        <dt>{{ t('overview.currentFormat') }}</dt><dd>{{ status.imageFormat || t('common.none') }}</dd>
        <dt>{{ t('overview.selfTest') }}</dt><dd>{{ status.selfTestActive ? t(`images.${status.selfTestPattern || 'dashboard'}`) : t('common.off') }}</dd>
        <dt>{{ t('overview.tcpStream') }}</dt><dd>{{ tcpEndpoint }}</dd>
        <dt>{{ t('overview.tcpConnection') }}</dt><dd>{{ status.tcpClientConnected ? `${status.tcpClientIp || t('common.connected')} / ${t('common.pendingBytes', { bytes: status.tcpPendingBytes })}` : t('common.idle') }}</dd>
        <dt>{{ t('overview.uptime') }}</dt><dd>{{ status.uptimeSec ? formatAge(status.uptimeSec) : t('common.secondsShort', { value: 0 }) }}</dd>
        <dt>{{ t('overview.standbyAction') }}</dt><dd>{{ formatDisplayAction(status.standbyAction) }}</dd>
        <dt>{{ t('overview.backlight') }}</dt><dd>{{ typeof status.backlightPercent === 'number' ? `${status.backlightPercent}%` : '-' }}</dd>
        <dt>{{ t('overview.refreshHz') }}</dt><dd>{{ formatHzX100(status.lcdRefreshHzX100) }}</dd>
        <dt>{{ t('overview.pixelClock') }}</dt><dd>{{ status.lcdPixelClockHz ? `${status.lcdPixelClockHz} Hz` : '0 Hz' }}</dd>
        <dt>{{ t('overview.lastFrame') }}</dt><dd>{{ status.perfFrameLastMs ? formatMs(status.perfFrameLastMs) : t('common.noData') }}</dd>
        <dt>{{ t('overview.lastValidate') }}</dt><dd>{{ status.perfValidateLastMs ? formatMs(status.perfValidateLastMs) : t('common.noData') }}</dd>
        <dt>{{ t('overview.lastRender') }}</dt><dd>{{ status.perfRenderLastMs ? formatMs(status.perfRenderLastMs) : t('common.noData') }}</dd>
        <dt>{{ t('overview.throughput') }}</dt><dd>{{ formatThroughput(status.perfLastBytesPerSec) }}</dd>
      </dl>
      <div class="button-row">
        <button class="primary" type="button" :disabled="busy.status" @click="refreshAll">{{ t('overview.refreshStatus') }}</button>
        <button class="ghost-button" type="button" @click="repaintScreen">{{ t('overview.repaint') }}</button>
        <button class="danger-button" type="button" @click="clearCurrentImage">{{ t('overview.clearImage') }}</button>
      </div>
    </article>

    <article class="card span-7">
      <div class="card-head">
        <h2>{{ t('overview.echo') }}</h2>
      </div>
      <div class="device-echo-top">
        <div class="echo-row">
          <span>{{ t('overview.cache') }}</span>
          <strong>{{ status.imagePresent ? status.lastUploadFileName || t('common.current') : t('overview.noImage') }}</strong>
        </div>
        <div class="echo-row">
          <span>{{ t('overview.screenMode') }}</span>
          <strong>{{ modeLabel }}</strong>
        </div>
        <div class="echo-row">
          <span>{{ t('overview.standbyPolicy') }}</span>
          <strong>{{ status.standbyTimeoutSec ? `${formatAge(status.standbyTimeoutSec)} / ${formatDisplayAction(status.standbyAction)}` : t('common.disabled') }}</strong>
        </div>
        <div class="echo-row">
          <span>{{ t('overview.lastSource') }}</span>
          <strong>{{ formatSource(status.perfLastSource) }}</strong>
        </div>
        <div class="echo-row">
          <span>{{ t('overview.renderPath') }}</span>
          <strong>{{ formatRenderPath(status.perfLastRenderPath) }}</strong>
        </div>
        <div class="echo-row">
          <span>{{ t('overview.tcpAccess') }}</span>
          <strong>{{ status.tcpStreamPort ? `:${status.tcpStreamPort}` : t('common.disabled') }}</strong>
        </div>
        <div class="echo-row">
          <span>{{ t('overview.wifiRuntime') }}</span>
          <strong>{{ `${status.hostname || projectName} / ${formatPowerSave(status.wifiPowerSave)} / ${status.wifiTxPowerText || '-'}` }}</strong>
        </div>
        <div class="echo-row">
          <span>{{ t('overview.avgPeak') }}</span>
          <strong>{{ formatMs(status.perfFrameAvgMs) }} / {{ formatMs(status.perfFrameMaxMs) }}</strong>
        </div>
        <div class="echo-row">
          <span>{{ t('overview.totalFrames') }}</span>
          <strong>{{ status.perfFrameCount || 0 }}</strong>
        </div>
      </div>
      <div class="preview-frame">
        <img v-if="previewUrl" :src="previewUrl" alt="device preview" />
        <div v-else class="preview-empty">
          {{ status.selfTestActive ? t('overview.selfTestPreview') : status.imagePresent && !status.imagePreviewAvailable ? t('overview.noPreview') : t('overview.noImage') }}
        </div>
      </div>
    </article>
  </section>
</template>
