import { computed, onBeforeUnmount, reactive, ref, watch } from 'vue'
import { buildTcpGuide, buildUploadGuide } from './protocolGuides.js'
import { useUiI18n } from './useUiI18n.js'

function createEmptyUser(index) {
  return {
    index,
    enabled: false,
    name: '',
    displayName: `user-${index + 1}`,
    httpKey: '',
    tcpKey: '',
    priority: 0,
    online: false,
    active: false,
    sessionCount: 0,
    lastSeenAgeSec: 0,
    lastProtocol: '',
    lastIp: ''
  }
}

function createEmptyUsers() {
  return Array.from({ length: 8 }, (_, index) => createEmptyUser(index))
}

export function useMonitorConsole() {
  let toastTimer = 0
  const { locale, t } = useUiI18n()
  const storedUploadToken = typeof window !== 'undefined' ? window.sessionStorage.getItem('monitor-upload-token') || '' : ''
  const storedAdminPassword =
    typeof window !== 'undefined' ? window.sessionStorage.getItem('esp32screenserver-admin-password') || '' : ''
  const tabs = computed(() => [
    { key: 'overview', title: t('tabs.overview') },
    { key: 'images', title: t('tabs.images') },
    { key: 'settings', title: t('tabs.settings') },
    { key: 'users', title: t('tabs.users') },
    { key: 'logs', title: t('tabs.logs') },
    { key: 'firmware', title: t('tabs.firmware') }
  ])

  const busy = reactive({
    status: false,
    config: false,
    security: false,
    upload: false,
    firmware: false,
    users: false
  })

  const uploadToken = ref(storedUploadToken)
  const adminPassword = ref(storedAdminPassword)
  const projectName = ref('ESP32ScreenServer')
  const previewUrl = ref('')
  const runtimeMessage = ref('loading...')
  const toast = reactive({
    visible: false,
    type: 'success',
    message: ''
  })
  const selectedFile = ref(null)
  const selectedFileUrl = ref('')
  const selectedChecks = ref([t('runtime.waitingJpeg')])
  const selectedSummary = reactive({
    name: t('runtime.unselected'),
    sizeType: '-',
    dimensions: '-',
    verdict: t('runtime.waitingSelection'),
    accepted: false
  })

  const users = ref(createEmptyUsers())
  const sessions = ref([])
  const auth = reactive({
    required: true,
    authenticated: false,
    checking: false,
    message: ''
  })

  const status = reactive({
    ip: '',
    screenMode: 'boot',
    status: 'loading',
    lastError: '',
    lastHint: '',
    imagePresent: false,
    imagePreviewAvailable: false,
    imageWidth: 0,
    imageHeight: 0,
    imageBytes: 0,
    imageFormat: 'none',
    lastUploadFileName: '',
    lastUploadAgeSec: 0,
    logCount: 0,
    historyCount: 0,
    wifiConnected: false,
    wifiConfigured: false,
    wifiMode: 'offline',
    wifiApActive: false,
    wifiApSsid: '',
    wifiApIp: '',
    wifiApReason: '',
    wifiApPassword: '',
    hostname: '',
    wifiPowerSave: 'off',
    wifiTxPowerQuarterDbm: 78,
    wifiTxPowerText: '19.5 dBm',
    wifiAutoReconnect: true,
    imageTimedOut: false,
    standbyActive: false,
    standbyAction: 'dim',
    backlightPercent: 100,
    imageUrl: '/api/image',
    selfTestActive: false,
    selfTestPattern: '',
    tcpStreamPort: 9100,
    tcpIdleTimeoutSec: 120,
    tcpClientConnected: false,
    tcpClientIp: '',
    tcpFrames: 0,
    tcpLastFrameAgeSec: 0,
    tcpPendingBytes: 0,
    tcpClientPriority: 0,
    tcpClientUser: '',
    tcpActiveSessionId: 0,
    tcpOnlineClients: 0,
    tcpProtocol: 'ESP32MON/3-JSONACK',
    tcpRequestHeaderBytes: 36,
    tcpResponseHeaderBytes: 44,
    tcpLowerPriorityMode: 'discard',
    perfValidateLastMs: 0,
    perfValidateAvgMs: 0,
    perfValidateMaxMs: 0,
    perfRenderLastMs: 0,
    perfRenderAvgMs: 0,
    perfRenderMaxMs: 0,
    perfFrameLastMs: 0,
    perfFrameAvgMs: 0,
    perfFrameMaxMs: 0,
    perfRepaintLastMs: 0,
    perfRepaintAvgMs: 0,
    perfRepaintMaxMs: 0,
    perfFrameCount: 0,
    perfLastFrameBytes: 0,
    perfLastFrameWidth: 0,
    perfLastFrameHeight: 0,
    perfLastBytesPerSec: 0,
    perfLastSource: '',
    perfLastRenderPath: '',
    perfLastAgeMs: 0,
    lcdPixelClockHz: 0,
    lcdRefreshHzX100: 0,
    uptimeSec: 0
  })

  const config = reactive({
    maxUploadKb: 2048,
    maxImageWidth: 800,
    maxImageHeight: 480,
    maxImagePixels: 6000000,
    backgroundColor: '#000000',
    wifiPowerSave: 'off',
    wifiTxPowerQuarterDbm: 78,
    wifiAutoReconnect: true,
    imageTimeoutSec: 0,
    standbyTimeoutSec: 0,
    standbyAction: 'dim',
    clearBeforeDraw: false,
    keepImageOnTimeout: true,
    requireJpegMime: true,
    requireJpegExtension: true,
    preserveImageOnError: true,
    tcpStreamPort: 9100,
    tcpIdleTimeoutSec: 120,
    tcpDiscardLowerPriorityFrames: true
  })

  const security = reactive({
    wifiSsid: '',
    wifiPassword: '',
    wifiPasswordConfirm: '',
    wifiPasswordEdit: false,
    wifiPasswordConfigured: false,
    wifiHostname: 'esp32s3-display',
    adminPassword: '',
    adminPasswordConfirm: '',
    adminPasswordEdit: false,
    adminPasswordConfigured: false
  })

  const baseUrl = computed(() => window.location.origin)
  const uploadEndpoint = computed(() => `${baseUrl.value}/api/upload`)
  const updateEndpoint = computed(() => `${baseUrl.value}/api/update`)
  const usersEndpoint = computed(() => `${baseUrl.value}/api/users`)
  const tcpDisconnectEndpoint = computed(() => `${baseUrl.value}/api/tcp-sessions/disconnect`)
  const tcpEndpoint = computed(() => `tcp://${status.ip || window.location.hostname}:${config.tcpStreamPort}`)
  const modePillClass = computed(() => {
    if (status.screenMode === 'error') return 'pill danger'
    if (status.screenMode === 'timed_out') return 'pill warn'
    if (status.screenMode === 'standby') return 'pill warn'
    if (status.selfTestActive) return 'pill accent'
    return 'pill'
  })
  const modeLabel = computed(() => {
    if (status.selfTestActive) return `${t('overview.selfTest')}: ${t(`images.${status.selfTestPattern || 'dashboard'}`)}`
    return t(`modes.${status.screenMode || 'unknown'}`)
  })
  const lowerPriorityModeLabel = computed(() =>
    config.tcpDiscardLowerPriorityFrames ? t('common.discard') : t('common.reject')
  )
  const provisioningMode = computed(() => status.wifiApActive || status.wifiMode === 'ap_config' || status.screenMode === 'ap_config')
  const canUploadImage = computed(() => selectedFile.value !== null && selectedSummary.accepted)

  function showToast(message, type = 'success') {
    if (!message) return
    if (toastTimer) {
      window.clearTimeout(toastTimer)
      toastTimer = 0
    }
    toast.message = message
    toast.type = type
    toast.visible = true
    toastTimer = window.setTimeout(() => {
      toast.visible = false
      toast.message = ''
    }, 2400)
  }

  const uploadGuide = computed(() =>
    buildUploadGuide(locale.value, {
      uploadEndpoint: uploadEndpoint.value,
      uploadToken: uploadToken.value,
      maxUploadKb: config.maxUploadKb,
      maxImageWidth: config.maxImageWidth,
      maxImageHeight: config.maxImageHeight,
      maxImagePixels: config.maxImagePixels,
      requireJpegExtension: config.requireJpegExtension,
      requireJpegMime: config.requireJpegMime
    })
  )

  const tcpGuide = computed(() =>
    buildTcpGuide(locale.value, {
      tcpProtocol: status.tcpProtocol,
      lowerPriorityModeLabel: lowerPriorityModeLabel.value,
      tcpEndpoint: tcpEndpoint.value,
      tcpRequestHeaderBytes: status.tcpRequestHeaderBytes,
      tcpResponseHeaderBytes: status.tcpResponseHeaderBytes
    })
  )

  function formatBytes(bytes) {
    const value = Number(bytes || 0)
    if (value < 1024) return `${value} B`
    if (value < 1024 * 1024) return `${(value / 1024).toFixed(1)} KB`
    return `${(value / (1024 * 1024)).toFixed(2)} MB`
  }

  function formatAge(seconds) {
    const value = Number(seconds || 0)
    const hours = Math.floor(value / 3600)
    const minutes = Math.floor((value % 3600) / 60)
    const remain = value % 60
    if (locale.value === 'zh') {
      if (hours > 0) return `${hours}小时 ${minutes}分 ${remain}秒`
      if (minutes > 0) return `${minutes}分 ${remain}秒`
      return `${remain}秒`
    }
    if (hours > 0) return `${hours}h ${minutes}m ${remain}s`
    if (minutes > 0) return `${minutes}m ${remain}s`
    return `${remain}s`
  }

  function formatMs(value) {
    return `${Number(value || 0)} ms`
  }

  function formatThroughput(bytesPerSec) {
    const value = Number(bytesPerSec || 0)
    if (value <= 0) return '0 B/s'
    if (value < 1024) return `${value} B/s`
    if (value < 1024 * 1024) return `${(value / 1024).toFixed(1)} KB/s`
    return `${(value / (1024 * 1024)).toFixed(2)} MB/s`
  }

  function formatHzX100(value) {
    return `${(Number(value || 0) / 100).toFixed(2)} Hz`
  }

  function formatPowerSave(value) {
    return t(`common.${value || 'off'}`)
  }

  function formatBoolean(value) {
    return value ? t('common.enabled') : t('common.disabled')
  }

  function formatMode(value) {
    return t(`modes.${value || 'unknown'}`)
  }

  function formatDisplayAction(value) {
    return t(`display.${value || 'dim'}`)
  }

  function formatRenderPath(value) {
    return t(`renderPath.${value || 'none'}`)
  }

  function formatSource(value) {
    const normalized = String(value || '').trim().toLowerCase()
    return t(`sources.${normalized || 'none'}`)
  }

  function uploadHeaders() {
    return uploadToken.value ? { 'X-Upload-Token': uploadToken.value } : {}
  }

  function adminHeaders(extraHeaders = {}) {
    const headers = { ...extraHeaders }
    if (adminPassword.value) {
      headers['X-Admin-Password'] = adminPassword.value
    }
    return headers
  }

  async function adminFetch(path, options = {}) {
    const nextOptions = { ...options }
    nextOptions.headers = adminHeaders(options.headers || {})
    const response = await fetch(path, nextOptions)
    if (response.status === 401) {
      auth.authenticated = false
      auth.message = adminPassword.value ? t('runtime.invalidPassword') : ''
    }
    return response
  }

  async function parseResponseMeta(response) {
    const text = await response.text()
    let data = null
    try {
      data = JSON.parse(text)
    } catch {
      data = null
    }
    const parts = []
    if (data?.message) parts.push(data.message)
    if (data?.hint) parts.push(data.hint)
    const message = parts.join(' | ') || text || (response.ok ? t('common.success') : t('common.failed'))
    return { text, data, message }
  }

  async function refreshAdminAuthStatus() {
    auth.checking = true
    try {
      const response = await adminFetch('/api/admin/auth', { cache: 'no-store' })
      const data = await response.json()
      projectName.value = data.projectName || 'ESP32ScreenServer'
      auth.required = data.required !== false
      auth.authenticated = !!data.authenticated
      auth.message = auth.authenticated ? '' : auth.message
      return auth.authenticated || !auth.required
    } catch (error) {
      auth.required = true
      auth.authenticated = false
      auth.message = t('runtime.connectFailed')
      return false
    } finally {
      auth.checking = false
    }
  }

  async function loginAdmin() {
    auth.checking = true
    try {
      const response = await adminFetch('/api/admin/auth', {
        method: 'POST',
        headers: { 'Content-Type': 'application/x-www-form-urlencoded' },
        body: new URLSearchParams({ password: adminPassword.value }).toString()
      })
      const data = await response.json()
      projectName.value = data.projectName || 'ESP32ScreenServer'
      auth.required = data.required !== false
      auth.authenticated = !!data.authenticated
      auth.message = response.ok && auth.authenticated ? '' : t('runtime.invalidPassword')
      if (response.ok && auth.authenticated) {
        await refreshAll()
        return true
      }
      return false
    } catch (error) {
      auth.authenticated = false
      auth.message = t('runtime.connectFailed')
      return false
    } finally {
      auth.checking = false
    }
  }

  function logoutAdmin() {
    auth.authenticated = false
    auth.message = ''
    adminPassword.value = ''
  }

  async function bootstrap() {
    const ready = await refreshAdminAuthStatus()
    if (ready) {
      await refreshAll()
    }
    return ready
  }

  async function refreshStatus() {
    busy.status = true
    try {
      const response = await adminFetch('/api/status', { cache: 'no-store' })
      if (!response.ok) {
        return false
      }
      const data = await response.json()
      Object.assign(status, data)
      projectName.value = data.projectName || projectName.value
      previewUrl.value = data.imagePresent && data.imagePreviewAvailable ? `${data.imageUrl || '/api/image'}?ts=${Date.now()}` : ''
      return true
    } finally {
      busy.status = false
    }
  }

  async function loadConfig() {
    busy.config = true
    try {
      const response = await adminFetch('/api/config', { cache: 'no-store' })
      if (!response.ok) {
        return false
      }
      const data = await response.json()
      projectName.value = data.projectName || projectName.value
      config.maxUploadKb = Math.round((data.maxUploadBytes || 0) / 1024)
      config.maxImageWidth = data.maxImageWidth || 800
      config.maxImageHeight = data.maxImageHeight || 480
      config.maxImagePixels = data.maxImagePixels || 6000000
      config.backgroundColor = data.backgroundColor || '#000000'
      config.wifiPowerSave = data.wifiPowerSave || 'off'
      config.wifiTxPowerQuarterDbm = data.wifiTxPowerQuarterDbm || 78
      config.wifiAutoReconnect = data.wifiAutoReconnect !== false
      config.imageTimeoutSec = data.imageTimeoutSec || 0
      config.standbyTimeoutSec = data.standbyTimeoutSec || 0
      config.standbyAction = data.standbyAction || 'dim'
      config.clearBeforeDraw = !!data.clearBeforeDraw
      config.keepImageOnTimeout = !!data.keepImageOnTimeout
      config.requireJpegMime = !!data.requireJpegMime
      config.requireJpegExtension = !!data.requireJpegExtension
      config.preserveImageOnError = !!data.preserveImageOnError
      config.tcpStreamPort = data.tcpStreamPort || 9100
      config.tcpIdleTimeoutSec = data.tcpIdleTimeoutSec || 120
      config.tcpDiscardLowerPriorityFrames = data.tcpLowerPriorityMode !== 'reject'
      return true
    } finally {
      busy.config = false
    }
  }

  async function loadSecurity() {
    busy.security = true
    try {
      const response = await adminFetch('/api/security', { cache: 'no-store' })
      if (!response.ok) {
        return false
      }
      const data = await response.json()
      projectName.value = data.projectName || projectName.value
      security.wifiSsid = data.wifiSsid || ''
      security.wifiHostname = data.wifiHostname || 'esp32s3-display'
      security.wifiPassword = ''
      security.wifiPasswordConfirm = ''
      security.wifiPasswordEdit = false
      security.wifiPasswordConfigured = !!data.wifiConfigured
      security.adminPassword = ''
      security.adminPasswordConfirm = ''
      security.adminPasswordEdit = false
      security.adminPasswordConfigured = !!data.adminPasswordConfigured
      return true
    } finally {
      busy.security = false
    }
  }

  async function refreshLogs() {
    const response = await adminFetch('/api/logs?limit=48', { cache: 'no-store' })
    if (!response.ok) {
      runtimeMessage.value = auth.message || t('runtime.unauthorized')
      return false
    }
    const data = await response.json()
    const items = data.items || []
    runtimeMessage.value = items.length
      ? items.map((item) => `[${item.atSec}s] ${item.level.toUpperCase()} ${item.message}`).join('\n')
      : t('runtime.noLogs')
    return true
  }

  async function refreshUsers(options = {}) {
    const background = options?.background === true
    if (!background) busy.users = true
    try {
      const response = await adminFetch('/api/users', { cache: 'no-store' })
      const text = await response.text()
      if (!response.ok) {
        users.value = createEmptyUsers()
        sessions.value = []
        return false
      }
      const data = JSON.parse(text)
      users.value = (data.users || []).map((item, index) => ({
        ...createEmptyUser(index),
        ...item
      }))
      while (users.value.length < Number(data.maxUsers || 8)) {
        users.value.push(createEmptyUser(users.value.length))
      }
      sessions.value = data.sessions || []
      return true
    } catch (error) {
      return false
    } finally {
      if (!background) busy.users = false
    }
  }

  async function refreshAll() {
    if (auth.required && !auth.authenticated) {
      return false
    }
    const results = await Promise.allSettled([refreshStatus(), loadConfig(), loadSecurity(), refreshLogs(), refreshUsers()])
    return results.every((result) => result.status === 'fulfilled' && result.value !== false)
  }

  function resetSelectedPreview() {
    if (selectedFileUrl.value) {
      URL.revokeObjectURL(selectedFileUrl.value)
      selectedFileUrl.value = ''
    }
    selectedFile.value = null
    selectedSummary.name = t('runtime.unselected')
    selectedSummary.sizeType = '-'
    selectedSummary.dimensions = '-'
    selectedSummary.verdict = t('runtime.waitingSelection')
    selectedSummary.accepted = false
    selectedChecks.value = [t('runtime.waitingJpeg')]
  }

  async function selectImageFile(file) {
    resetSelectedPreview()
    if (!file) return

    selectedFile.value = file
    selectedSummary.name = file.name
    selectedSummary.sizeType = `${formatBytes(file.size)} / ${file.type || t('common.unknown')}`

    const checks = []
    let ok = true
    const maxBytes = Number(config.maxUploadKb || 0) * 1024

    if (config.requireJpegExtension && !/\.jpe?g$/i.test(file.name)) {
      checks.push(t('runtime.extInvalid'))
      ok = false
    } else {
      checks.push(t('runtime.extOk'))
    }

    if (config.requireJpegMime && file.type && file.type !== 'image/jpeg') {
      checks.push(t('runtime.mimeReject', { value: file.type }))
      ok = false
    } else {
      checks.push(t('runtime.mimeValue', { value: file.type || t('runtime.browserNotProvided') }))
    }

    if (maxBytes && file.size > maxBytes) {
      checks.push(t('runtime.sizeOver', { value: formatBytes(file.size) }))
      ok = false
    } else {
      checks.push(t('runtime.sizeOk', { value: formatBytes(file.size) }))
    }

    const objectUrl = URL.createObjectURL(file)
    selectedFileUrl.value = objectUrl

    try {
      const image = await new Promise((resolve, reject) => {
        const img = new Image()
        img.onload = () => resolve(img)
        img.onerror = reject
        img.src = objectUrl
      })

      const width = image.naturalWidth
      const height = image.naturalHeight
      const pixels = width * height
      selectedSummary.dimensions = `${width} x ${height}`

      if (width > Number(config.maxImageWidth || 800) || height > Number(config.maxImageHeight || 480)) {
        checks.push(t('runtime.dimOver', { value: `${width}x${height}` }))
        ok = false
      } else {
        checks.push(t('runtime.dimOk', { value: `${width}x${height}` }))
      }

      if (pixels > Number(config.maxImagePixels || 0)) {
        checks.push(t('runtime.pixelsOver', { value: String(pixels) }))
        ok = false
      } else {
        checks.push(t('runtime.pixelsOk', { value: String(pixels) }))
      }
    } catch {
      checks.push(t('runtime.decodeFail'))
      ok = false
    }

    checks.push(t('runtime.finalDevice'))
    selectedSummary.verdict = ok ? t('runtime.uploadable') : t('runtime.needsFix')
    selectedSummary.accepted = ok
    selectedChecks.value = checks
  }

  async function saveConfig() {
    busy.config = true
    try {
      const params = new URLSearchParams()
      params.set('maxUploadKb', String(config.maxUploadKb || 2048))
      params.set('maxImageWidth', String(config.maxImageWidth || 800))
      params.set('maxImageHeight', String(config.maxImageHeight || 480))
      params.set('maxImagePixels', String(config.maxImagePixels || 6000000))
      params.set('backgroundColor', config.backgroundColor)
      params.set('wifiPowerSave', config.wifiPowerSave || 'off')
      params.set('wifiTxPowerQuarterDbm', String(config.wifiTxPowerQuarterDbm || 78))
      params.set('wifiAutoReconnect', config.wifiAutoReconnect ? '1' : '0')
      params.set('imageTimeoutSec', String(config.imageTimeoutSec || 0))
      params.set('standbyTimeoutSec', String(config.standbyTimeoutSec || 0))
      params.set('standbyAction', config.standbyAction || 'dim')
      params.set('tcpStreamPort', String(config.tcpStreamPort || 9100))
      params.set('tcpIdleTimeoutSec', String(config.tcpIdleTimeoutSec || 120))
      params.set('tcpDiscardLowerPriorityFrames', config.tcpDiscardLowerPriorityFrames ? '1' : '0')
      params.set('persist', '1')
      if (config.clearBeforeDraw) params.set('clearBeforeDraw', '1')
      if (config.keepImageOnTimeout) params.set('keepImageOnTimeout', '1')
      if (config.requireJpegMime) params.set('requireJpegMime', '1')
      if (config.requireJpegExtension) params.set('requireJpegExtension', '1')
      if (config.preserveImageOnError) params.set('preserveImageOnError', '1')
      const response = await adminFetch('/api/config', {
        method: 'POST',
        headers: { 'Content-Type': 'application/x-www-form-urlencoded' },
        body: params.toString()
      })
      const meta = await parseResponseMeta(response)
      showToast(meta.message, response.ok ? 'success' : 'error')
      if (response.ok) {
        await Promise.all([refreshStatus(), loadConfig(), refreshUsers(), refreshLogs()])
      }
      return response.ok
    } finally {
      busy.config = false
    }
  }

  async function saveWifiSecurity() {
    const wifiPassword = String(security.wifiPassword || '')
    const wifiPasswordConfirm = String(security.wifiPasswordConfirm || '')

    if (security.wifiPasswordEdit && wifiPassword !== wifiPasswordConfirm) {
      showToast(t('runtime.wifiMismatch'), 'error')
      return false
    }
    if (!window.confirm(t('runtime.confirmWifiSave'))) {
      return false
    }

    busy.security = true
    try {
      const params = new URLSearchParams()
      params.set('wifiSsid', security.wifiSsid || '')
      params.set('wifiHostname', security.wifiHostname || 'esp32s3-display')
      if (security.wifiPasswordEdit) {
        params.set('wifiPassword', wifiPassword)
      }
      params.set('persist', '1')
      const response = await adminFetch('/api/security', {
        method: 'POST',
        headers: { 'Content-Type': 'application/x-www-form-urlencoded' },
        body: params.toString()
      })
      const meta = await parseResponseMeta(response)
      showToast(meta.message, response.ok ? 'success' : 'error')
      if (response.ok) {
        await Promise.all([refreshStatus(), loadConfig(), loadSecurity(), refreshUsers(), refreshLogs()])
      }
      return response.ok
    } finally {
      busy.security = false
    }
  }

  async function saveAdminSecurity() {
    const adminPasswordDraft = String(security.adminPassword || '')
    const adminPasswordConfirm = String(security.adminPasswordConfirm || '')

    if (!security.adminPasswordEdit) {
      showToast(t('runtime.adminEditDisabled'), 'error')
      return false
    }
    if (adminPasswordDraft !== adminPasswordConfirm) {
      showToast(t('runtime.adminMismatch'), 'error')
      return false
    }
    if (!window.confirm(t('runtime.confirmAdminSave'))) {
      return false
    }

    busy.security = true
    try {
      const params = new URLSearchParams()
      params.set('adminPassword', adminPasswordDraft)
      params.set('persist', '1')
      const response = await adminFetch('/api/security', {
        method: 'POST',
        headers: { 'Content-Type': 'application/x-www-form-urlencoded' },
        body: params.toString()
      })
      const meta = await parseResponseMeta(response)
      showToast(meta.message, response.ok ? 'success' : 'error')
      if (response.ok) {
        adminPassword.value = adminPasswordDraft.trim()
        await Promise.all([refreshStatus(), loadSecurity(), refreshLogs()])
      }
      return response.ok
    } finally {
      busy.security = false
    }
  }

  async function saveUsers(nextUsers = users.value) {
    busy.users = true
    try {
      const params = new URLSearchParams()
      nextUsers.forEach((user, index) => {
        params.set(`user${index}Enabled`, user.enabled ? '1' : '0')
        params.set(`user${index}Name`, user.name || '')
        params.set(`user${index}HttpKey`, user.httpKey || '')
        params.set(`user${index}TcpKey`, user.tcpKey || '')
        params.set(`user${index}Priority`, String(user.priority || 0))
      })
      params.set('persist', '1')
      const response = await adminFetch('/api/users', {
        method: 'POST',
        headers: { 'Content-Type': 'application/x-www-form-urlencoded' },
        body: params.toString()
      })
      const meta = await parseResponseMeta(response)
      showToast(meta.message, response.ok ? 'success' : 'error')
      if (response.ok) {
        await Promise.all([refreshUsers(), refreshStatus(), refreshLogs()])
      }
      return response.ok
    } finally {
      busy.users = false
    }
  }

  async function disconnectTcpSession(sessionId) {
    const params = new URLSearchParams()
    params.set('sessionId', String(sessionId))
    const response = await adminFetch('/api/tcp-sessions/disconnect', {
      method: 'POST',
      headers: { 'Content-Type': 'application/x-www-form-urlencoded' },
      body: params.toString()
    })
    const meta = await parseResponseMeta(response)
    showToast(meta.message, response.ok ? 'success' : 'error')
    await Promise.all([refreshUsers(), refreshStatus(), refreshLogs()])
    return response.ok
  }

  async function uploadImage() {
    if (!selectedFile.value) {
      showToast(t('runtime.chooseImageFirst'), 'error')
      return false
    }

    busy.upload = true
    try {
      const formData = new FormData()
      formData.append('file', selectedFile.value)
      const response = await fetch('/api/upload', {
        method: 'POST',
        headers: uploadHeaders(),
        body: formData
      })
      const meta = await parseResponseMeta(response)
      showToast(meta.message, response.ok ? 'success' : 'error')
      await Promise.all([refreshStatus(), refreshLogs(), refreshUsers()])
      return response.ok
    } finally {
      busy.upload = false
    }
  }

  async function uploadFirmware(file) {
    if (!file) {
      showToast(t('runtime.chooseFirmwareFirst'), 'error')
      return false
    }

    busy.firmware = true
    try {
      const formData = new FormData()
      formData.append('firmware', file)
      const response = await adminFetch('/api/update', {
        method: 'POST',
        body: formData
      })
      const meta = await parseResponseMeta(response)
      showToast(meta.message, response.ok ? 'success' : 'error')
      await Promise.all([refreshStatus(), refreshLogs()])
      return response.ok
    } finally {
      busy.firmware = false
    }
  }

  async function postSimple(path, successMessage, contentType = null, body = null) {
    const headers = contentType ? { 'Content-Type': contentType } : undefined
    const response = await adminFetch(path, {
      method: 'POST',
      headers,
      body
    })
    const meta = await parseResponseMeta(response)
    showToast(meta.message || successMessage, response.ok ? 'success' : 'error')
    await Promise.all([refreshStatus(), refreshLogs(), refreshUsers()])
    return response.ok
  }

  function repaintScreen() {
    return postSimple('/api/repaint', t('runtime.requestRepaint'))
  }

  function clearCurrentImage() {
    return postSimple('/api/clear', t('runtime.requestClear'))
  }

  function clearLogsAction() {
    return postSimple('/api/logs/clear', t('runtime.logsCleared'))
  }

  function rebootDevice() {
    return postSimple('/api/reboot', t('runtime.rebooting'))
  }

  async function runSelfTest(pattern) {
    const params = new URLSearchParams()
    params.set('pattern', pattern)
    const response = await adminFetch('/api/test-pattern', {
      method: 'POST',
      headers: { 'Content-Type': 'application/x-www-form-urlencoded' },
      body: params.toString()
    })
    const meta = await parseResponseMeta(response)
    showToast(meta.message, response.ok ? 'success' : 'error')
    await Promise.all([refreshStatus(), refreshLogs()])
    return response.ok
  }

  onBeforeUnmount(() => {
    if (selectedFileUrl.value) {
      URL.revokeObjectURL(selectedFileUrl.value)
    }
    if (toastTimer) {
      window.clearTimeout(toastTimer)
    }
  })

  watch(
    uploadToken,
    (value) => {
      if (typeof window === 'undefined') return
      const trimmed = value.trim()
      if (trimmed) {
        window.sessionStorage.setItem('monitor-upload-token', trimmed)
      } else {
        window.sessionStorage.removeItem('monitor-upload-token')
      }
    },
    { flush: 'post' }
  )

  watch(
    adminPassword,
    (value) => {
      if (typeof window === 'undefined') return
      const trimmed = value.trim()
      if (trimmed) {
        window.sessionStorage.setItem('esp32screenserver-admin-password', trimmed)
      } else {
        window.sessionStorage.removeItem('esp32screenserver-admin-password')
      }
    },
    { flush: 'post' }
  )

  return {
    adminPassword,
    auth,
    baseUrl,
    bootstrap,
    busy,
    canUploadImage,
    clearCurrentImage,
    clearLogsAction,
    config,
    disconnectTcpSession,
    formatAge,
    formatBoolean,
    formatBytes,
    formatDisplayAction,
    formatHzX100,
    formatMs,
    formatMode,
    formatPowerSave,
    formatRenderPath,
    formatSource,
    formatThroughput,
    loginAdmin,
    loadConfig,
    loadSecurity,
    logoutAdmin,
    lowerPriorityModeLabel,
    provisioningMode,
    modeLabel,
    modePillClass,
    previewUrl,
    projectName,
    refreshAll,
    refreshAdminAuthStatus,
    refreshLogs,
    refreshStatus,
    refreshUsers,
    repaintScreen,
    rebootDevice,
    runSelfTest,
    saveConfig,
    saveAdminSecurity,
    saveWifiSecurity,
    saveUsers,
    selectImageFile,
    selectedChecks,
    selectedFileUrl,
    selectedSummary,
    sessions,
    status,
    tabs,
    tcpGuide,
    tcpDisconnectEndpoint,
    tcpEndpoint,
    updateEndpoint,
    uploadToken,
    uploadGuide,
    uploadEndpoint,
    uploadFirmware,
    uploadImage,
    users,
    usersEndpoint,
    runtimeMessage,
    security,
    toast
  }
}
