<script setup>
import { useUiI18n } from '../../composables/useUiI18n.js'

defineProps({
  clearLogsAction: { type: Function, required: true },
  refreshLogs: { type: Function, required: true },
  runtimeMessage: { type: String, required: true }
})

const { t } = useUiI18n()
</script>

<template>
  <section class="panel-grid">
    <article class="card span-12">
      <div class="card-head">
        <h2>{{ t('logs.title') }}</h2>
        <div class="button-row">
          <button class="ghost-button" type="button" @click="refreshLogs">{{ t('logs.refresh') }}</button>
          <button class="danger-button" type="button" @click="clearLogsAction">{{ t('logs.clear') }}</button>
        </div>
      </div>
      <pre class="console-log tall">{{ runtimeMessage }}</pre>
    </article>
  </section>
</template>
