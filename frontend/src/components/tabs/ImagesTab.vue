<script setup>
import { computed, ref } from 'vue'
import { useUiI18n } from '../../composables/useUiI18n.js'

const props = defineProps({
  busy: { type: Object, required: true },
  canUploadImage: { type: Boolean, required: true },
  clearCurrentImage: { type: Function, required: true },
  repaintScreen: { type: Function, required: true },
  runSelfTest: { type: Function, required: true },
  selectImageFile: { type: Function, required: true },
  selectedChecks: { type: Array, required: true },
  selectedFileUrl: { type: String, required: true },
  selectedSummary: { type: Object, required: true },
  tcpEndpoint: { type: String, required: true },
  tcpGuide: { type: Object, required: true },
  uploadEndpoint: { type: String, required: true },
  uploadToken: { type: String, required: true },
  uploadGuide: { type: Object, required: true },
  uploadImage: { type: Function, required: true }
})

const emit = defineEmits(['update:upload-token'])

const copyMessage = ref('')
const copyState = ref('')
const activeGuideKey = ref('')
let copyMessageTimer = 0
const { t } = useUiI18n()

const guideMap = computed(() => ({
  http: props.uploadGuide,
  tcp: props.tcpGuide
}))

const activeGuide = computed(() => guideMap.value[activeGuideKey.value] || null)

function onImageChange(event) {
  const file = event.target.files?.[0] ?? null
  props.selectImageFile(file)
}

function openGuide(key) {
  activeGuideKey.value = key
}

function closeGuide() {
  activeGuideKey.value = ''
}

function buildGuideCopy(guide) {
  if (!guide) return ''
  const lines = [guide.title, '', guide.summary]
  for (const section of guide.sections || []) {
    lines.push('', `## ${section.title}`)
    if (section.summary) {
      lines.push(section.summary)
    }
    if (section.kind === 'block') {
      lines.push('```text', section.content || '', '```')
      continue
    }
    if (section.kind === 'table') {
      const columns = section.columns || []
      const rows = section.rows || []
      if (columns.length) {
        lines.push(`| ${columns.join(' | ')} |`)
        lines.push(`| ${columns.map(() => '---').join(' | ')} |`)
      }
      for (const row of rows) {
        lines.push(`| ${row.join(' | ')} |`)
      }
      continue
    }
    for (const item of section.items || []) {
      lines.push(`- ${item}`)
    }
  }
  return lines.join('\n')
}

function legacyCopyText(text) {
  const textarea = document.createElement('textarea')
  textarea.value = text
  textarea.setAttribute('readonly', 'readonly')
  textarea.style.position = 'fixed'
  textarea.style.top = '-1000px'
  textarea.style.left = '-1000px'
  document.body.appendChild(textarea)
  textarea.focus()
  textarea.select()
  textarea.setSelectionRange(0, textarea.value.length)
  let copied = false
  try {
    copied = document.execCommand('copy')
  } finally {
    document.body.removeChild(textarea)
  }
  return copied
}

async function copyText(text, label) {
  if (copyMessageTimer) {
    window.clearTimeout(copyMessageTimer)
    copyMessageTimer = 0
  }
  try {
    if (navigator.clipboard && window.isSecureContext) {
      await navigator.clipboard.writeText(text)
      copyMessage.value = t('images.copyOk', { label })
      copyState.value = 'success'
      return
    }
    if (legacyCopyText(text)) {
      copyMessage.value = t('images.copyOk', { label })
      copyState.value = 'success'
      return
    }
    copyMessage.value = t('images.copyFail', { label })
    copyState.value = 'error'
  } catch {
    if (legacyCopyText(text)) {
      copyMessage.value = t('images.copyOk', { label })
      copyState.value = 'success'
    } else {
      copyMessage.value = t('images.copyFail', { label })
      copyState.value = 'error'
    }
  }
  copyMessageTimer = window.setTimeout(() => {
    copyMessage.value = ''
    copyState.value = ''
  }, 2200)
}
</script>

<template>
  <section class="panel-grid">
    <article class="card span-6">
      <div class="card-head">
        <h2>{{ t('images.httpTitle') }}</h2>
        <div class="button-row">
          <button class="ghost-button" type="button" @click="openGuide('http')">{{ t('images.viewGuide') }}</button>
          <button class="ghost-button" type="button" @click="copyText(buildGuideCopy(uploadGuide), t('images.httpTitle'))">{{ t('images.copy') }}</button>
        </div>
      </div>
      <div class="protocol-meta">
        <span>{{ t('images.endpoint') }}</span>
        <strong>{{ uploadEndpoint }}</strong>
      </div>
      <p class="doc-summary">{{ uploadGuide.summary }}</p>
    </article>

    <article class="card span-6">
      <div class="card-head">
        <h2>{{ t('images.tcpTitle') }}</h2>
        <div class="button-row">
          <button class="ghost-button" type="button" @click="openGuide('tcp')">{{ t('images.viewGuide') }}</button>
          <button class="ghost-button" type="button" @click="copyText(buildGuideCopy(tcpGuide), t('images.tcpTitle'))">{{ t('images.copy') }}</button>
        </div>
      </div>
      <div class="protocol-meta">
        <span>{{ t('images.endpoint') }}</span>
        <strong>{{ tcpEndpoint }}</strong>
      </div>
      <p class="doc-summary">{{ tcpGuide.summary }}</p>
    </article>

    <article class="card span-7">
      <div class="card-head">
        <h2>{{ t('images.workbench') }}</h2>
      </div>
      <div class="workbench-grid">
        <label class="dropzone" for="image-file">
          <strong>{{ t('images.chooseJpeg') }}</strong>
          <span>{{ t('images.chooseJpegHint') }}</span>
        </label>
        <input
          :value="uploadToken"
          type="text"
          autocomplete="off"
          :placeholder="t('images.httpUserKey')"
          @input="emit('update:upload-token', $event.target.value)"
        />
        <input id="image-file" type="file" accept=".jpg,.jpeg,image/jpeg" @change="onImageChange" />
      </div>
      <div class="button-row">
        <button class="primary" type="button" :disabled="busy.upload || !canUploadImage" @click="uploadImage">{{ t('images.upload') }}</button>
        <button class="ghost-button" type="button" @click="repaintScreen">{{ t('images.repaint') }}</button>
        <button class="danger-button" type="button" @click="clearCurrentImage">{{ t('images.clear') }}</button>
      </div>
      <div class="button-row">
        <button class="ghost-button" type="button" @click="runSelfTest('dashboard')">{{ t('images.dashboard') }}</button>
        <button class="ghost-button" type="button" @click="runSelfTest('colorbars')">{{ t('images.colorbars') }}</button>
        <button class="ghost-button" type="button" @click="runSelfTest('grid')">{{ t('images.grid') }}</button>
        <button class="warn-button" type="button" @click="runSelfTest('off')">{{ t('images.exit') }}</button>
      </div>
    </article>

    <article class="card span-5">
      <div class="card-head">
        <h2>{{ t('images.preview') }}</h2>
      </div>
      <div class="mini-grid">
        <div class="mini-card"><span>{{ t('images.file') }}</span><strong>{{ selectedSummary.name }}</strong></div>
        <div class="mini-card"><span>{{ t('images.sizeType') }}</span><strong>{{ selectedSummary.sizeType }}</strong></div>
        <div class="mini-card"><span>{{ t('images.dimensions') }}</span><strong>{{ selectedSummary.dimensions }}</strong></div>
        <div class="mini-card"><span>{{ t('images.verdict') }}</span><strong>{{ selectedSummary.verdict }}</strong></div>
      </div>
      <div class="preview-frame">
        <img v-if="selectedFileUrl" :src="selectedFileUrl" alt="selected preview" />
        <div v-else class="preview-empty">{{ t('images.noImageSelected') }}</div>
      </div>
      <ul class="check-result-list">
        <li v-for="item in selectedChecks" :key="item">{{ item }}</li>
      </ul>
    </article>

    <div v-if="activeGuide" class="modal-backdrop" @click.self="closeGuide">
      <section class="modal-card">
        <div class="card-head">
          <h2>{{ activeGuide.title }}</h2>
          <div class="button-row">
            <button class="ghost-button" type="button" @click="copyText(buildGuideCopy(activeGuide), activeGuide.title)">{{ t('images.copy') }}</button>
            <button class="danger-button slim" type="button" @click="closeGuide">{{ t('images.close') }}</button>
          </div>
        </div>
        <p class="doc-summary large">{{ activeGuide.summary }}</p>
        <section v-for="section in activeGuide.sections" :key="section.title" class="doc-section">
          <h3>{{ section.title }}</h3>
          <p v-if="section.summary" class="doc-note">{{ section.summary }}</p>
          <ol v-if="section.kind === 'steps'" class="doc-steps">
            <li v-for="item in section.items" :key="item">{{ item }}</li>
          </ol>
          <pre v-else-if="section.kind === 'block'" class="doc-code">{{ section.content }}</pre>
          <div v-else-if="section.kind === 'table'" class="doc-table-wrap">
            <table class="doc-table">
              <thead>
                <tr>
                  <th v-for="column in section.columns" :key="column">{{ column }}</th>
                </tr>
              </thead>
              <tbody>
                <tr v-for="row in section.rows" :key="row.join('|')">
                  <td v-for="cell in row" :key="cell">{{ cell }}</td>
                </tr>
              </tbody>
            </table>
          </div>
          <ul v-else class="doc-list">
            <li v-for="item in section.items" :key="item">{{ item }}</li>
          </ul>
        </section>
      </section>
    </div>

    <div v-if="copyMessage" :class="['copy-toast', copyState]">
      {{ copyMessage }}
    </div>
  </section>
</template>
