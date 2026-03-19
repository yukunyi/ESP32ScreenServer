<script setup>
import { ref } from 'vue'
import { useUiI18n } from '../../composables/useUiI18n.js'

const props = defineProps({
  busy: { type: Object, required: true },
  rebootDevice: { type: Function, required: true },
  uploadFirmware: { type: Function, required: true }
})

const selectedFirmware = ref(null)
const { t } = useUiI18n()

function onFirmwareChange(event) {
  selectedFirmware.value = event.target.files?.[0] ?? null
}

function submitFirmware() {
  props.uploadFirmware(selectedFirmware.value)
}
</script>

<template>
  <section class="panel-grid">
    <article class="card span-6">
      <div class="card-head">
        <h2>{{ t('firmware.title') }}</h2>
      </div>
      <input type="file" accept=".bin,application/octet-stream" @change="onFirmwareChange" />
      <div class="button-row">
        <button class="primary" type="button" :disabled="busy.firmware" @click="submitFirmware">{{ t('firmware.uploadAndUpdate') }}</button>
        <button class="warn-button" type="button" @click="rebootDevice">{{ t('firmware.rebootOnly') }}</button>
      </div>
    </article>

    <article class="card span-6">
      <div class="card-head">
        <h2>{{ t('firmware.constraints') }}</h2>
      </div>
      <div class="mini-grid">
        <div class="mini-card"><span>{{ t('firmware.transport') }}</span><strong>{{ t('firmware.transportValue') }}</strong></div>
        <div class="mini-card"><span>{{ t('firmware.endpoint') }}</span><strong>/api/update</strong></div>
        <div class="mini-card"><span>{{ t('firmware.field') }}</span><strong>firmware</strong></div>
        <div class="mini-card"><span>{{ t('firmware.reboot') }}</span><strong>{{ t('firmware.rebootValue') }}</strong></div>
      </div>
    </article>
  </section>
</template>
