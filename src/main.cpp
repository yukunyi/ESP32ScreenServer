#include <Arduino.h>
#include <LittleFS.h>
#include <TJpg_Decoder.h>
#include <Update.h>
#include <WebServer.h>
#include <WiFi.h>
#include <esp_wifi.h>
#include <esp_heap_caps.h>
#include <esp_system.h>
#include <esp32-hal-ledc.h>
#include <esp32-hal-psram.h>
#include <gfxfont.h>
#include <img_converters.h>

#include "FreeSansBold10pt7b.h"
#include "FreeSerifBoldItalic12pt7b.h"
#include "generated_web_assets.h"
#include "panel_display_adapter.h"

namespace {

constexpr char kProjectName[] = "ESP32ScreenServer";
constexpr char kDefaultWifiHostname[] = "esp32screenserver";
constexpr char kSetupApSsidPrefix[] = "ESP32ScreenServer-";

constexpr uint8_t kBacklightPin = 2;
constexpr uint8_t kBacklightPwmChannel = 0;
constexpr uint32_t kBacklightPwmFreqHz = 5000UL;
constexpr uint8_t kBacklightPwmResolutionBits = 8;
constexpr uint8_t kActiveBacklightPercent = 100;
constexpr uint8_t kStandbyBacklightPercent = 12;
constexpr uint16_t kScreenWidth = 800;
constexpr uint16_t kScreenHeight = 480;
constexpr uint16_t kPanelHsyncFrontPorch = 180;
constexpr uint16_t kPanelHsyncPulseWidth = 30;
constexpr uint16_t kPanelHsyncBackPorch = 16;
constexpr uint16_t kPanelVsyncFrontPorch = 12;
constexpr uint16_t kPanelVsyncPulseWidth = 13;
constexpr uint16_t kPanelVsyncBackPorch = 10;
constexpr uint32_t kPanelPixelClockHz = 16000000UL;
constexpr uint16_t kFooterHeight = 56;
constexpr uint16_t kHeaderHeight = 64;
constexpr uint16_t BLACK = 0x0000;
constexpr uint16_t WHITE = 0xFFFF;
constexpr char kUploadTokenHeader[] = "X-Upload-Token";
constexpr char kAdminPasswordHeader[] = "X-Admin-Password";
constexpr uint32_t kDefaultMaxUploadBytes = 2U * 1024U * 1024U;
constexpr uint32_t kDefaultImageTimeoutSec = 0U;
constexpr uint32_t kWifiRetryIntervalMs = 15000UL;
constexpr uint32_t kTimedOutRefreshMs = 5000UL;
constexpr uint32_t kPendingRestartDelayMs = 1500UL;
constexpr uint32_t kMaxAcceptedJpegDimension = 8192U;
constexpr uint16_t kDefaultMaxImageWidth = kScreenWidth;
constexpr uint16_t kDefaultMaxImageHeight = kScreenHeight;
constexpr uint32_t kDefaultMaxImagePixels = 6000000UL;
constexpr size_t kLogCapacity = 48U;
constexpr size_t kLogLevelSize = 8U;
constexpr size_t kLogMessageSize = 192U;
constexpr size_t kHistoryCapacity = 16U;
constexpr size_t kHistoryStatusSize = 16U;
constexpr size_t kHistoryNameSize = 72U;
constexpr size_t kHistoryNoteSize = 144U;
constexpr size_t kDecodeSafetyReserveBytes = 96U * 1024U;
constexpr uint32_t kUploadBreadcrumbMagic = 0x55424D47UL;
constexpr char kConfigPath[] = "/config.txt";
constexpr char kSecurityPath[] = "/security.txt";
constexpr uint16_t kDefaultTcpStreamPort = 9100U;
constexpr uint16_t kDefaultTcpIdleTimeoutSec = 120U;
constexpr char kTcpProtocolVersion[] = "ESP32MON/3-JSONACK";
constexpr uint8_t kTcpProtocolVersionNumber = 3U;
constexpr uint8_t kTcpFrameMagic[4] = {'E', 'M', 'F', '3'};
constexpr uint8_t kTcpAckMagic[4] = {'E', 'M', 'A', '3'};
constexpr uint8_t kTcpRequestHeaderSize = 36U;
constexpr uint8_t kTcpResponseHeaderSize = 44U;
constexpr uint16_t kTcpMaxTokenBytes = 128U;
constexpr uint16_t kTcpMaxFileNameBytes = 96U;
constexpr size_t kMaxUsers = 8U;
constexpr size_t kMaxTcpClients = 4U;
constexpr size_t kTcpPayloadReadChunkBytes = 4096U;
constexpr size_t kTcpPerClientReadBudgetBytes = 32768U;

enum class ScreenMode : uint8_t {
  Boot,
  Provisioning,
  WaitingImage,
  ShowingImage,
  TimedOut,
  Standby,
  Error,
  UpdatingFirmware,
  SelfTest
};

enum class ImageFormat : uint8_t {
  None = 0,
  Jpeg = 1,
  Rgb565Le = 2,
  Rgb565LeRle = 3,
  Index8Rle = 4
};

enum class StandbyAction : uint8_t {
  Dim = 0,
  BacklightOff = 1
};

struct AppSettings {
  uint32_t maxUploadBytes = kDefaultMaxUploadBytes;
  uint16_t backgroundColor = 0x0000;
  bool clearBeforeDraw = false;
  String wifiSsid = "";
  String wifiPassword = "";
  String wifiHostname = kDefaultWifiHostname;
  String adminPassword = "";
  bool wifiPowerSave = false;
  uint8_t wifiTxPowerQuarterDbm = 78U;
  bool wifiAutoReconnect = true;
  uint32_t imageTimeoutSec = kDefaultImageTimeoutSec;
  uint32_t standbyTimeoutSec = 0U;
  StandbyAction standbyAction = StandbyAction::Dim;
  bool keepImageOnTimeout = true;
  uint16_t maxImageWidth = kDefaultMaxImageWidth;
  uint16_t maxImageHeight = kDefaultMaxImageHeight;
  uint32_t maxImagePixels = kDefaultMaxImagePixels;
  bool requireJpegMime = true;
  bool requireJpegExtension = true;
  bool preserveImageOnError = true;
  uint16_t tcpStreamPort = kDefaultTcpStreamPort;
  uint16_t tcpIdleTimeoutSec = kDefaultTcpIdleTimeoutSec;
  bool tcpDiscardLowerPriorityFrames = true;
};

struct UserAccount {
  bool enabled = false;
  String name = "";
  String httpKey = "";
  String tcpKey = "";
  uint8_t priority = 0U;
};

struct RuntimeState {
  ScreenMode screenMode = ScreenMode::Boot;
  String statusMessage = "Booting";
  String lastError = "";
  String lastHint = "";
  String lastUploadFileName = "";
  uint32_t lastImageBytes = 0;
  uint16_t lastImageWidth = 0;
  uint16_t lastImageHeight = 0;
  unsigned long lastImageAtMs = 0;
  unsigned long standbyReferenceAtMs = 0;
  unsigned long lastTimedScreenRefreshMs = 0;
  bool imageRestoredAtBoot = false;
  bool timeoutActive = false;
  bool standbyActive = false;
  bool selfTestActive = false;
  String selfTestPattern = "";
};

struct FileUploadState {
  uint8_t *buffer = nullptr;
  uint32_t capacity = 0;
  uint32_t bytesWritten = 0;
  int responseCode = 500;
  String responseMessage = "idle";
  String responseHint = "";
  String responseStage = "idle";
  uint32_t validateMs = 0;
  uint32_t renderMs = 0;
  uint32_t totalMs = 0;
  bool active = false;
  String fileName = "";
  String fieldName = "";
};

struct MemoryImageState {
  uint8_t *jpegBytes = nullptr;
  uint32_t jpegSize = 0;
  uint16_t width = 0;
  uint16_t height = 0;
  uint16_t paletteCount = 0;
  ImageFormat format = ImageFormat::None;
  String fileName = "";
};

struct FirmwareUpdateState {
  size_t bytesWritten = 0;
  int responseCode = 500;
  String responseMessage = "idle";
  bool active = false;
  bool success = false;
  String fileName = "";
};

struct ImageValidationResult {
  bool ok = false;
  uint16_t width = 0;
  uint16_t height = 0;
  uint32_t fileBytes = 0;
  uint8_t components = 0;
  String message = "";
  String hint = "";
};

struct UploadProcessResult {
  int code = 500;
  String message = "internal error";
  String hint = "";
  String stage = "idle";
  uint16_t width = 0;
  uint16_t height = 0;
  uint32_t bytes = 0;
  uint32_t validateMs = 0;
  uint32_t renderMs = 0;
  uint32_t totalMs = 0;
};

struct TimingStat {
  uint32_t lastMs = 0;
  uint32_t maxMs = 0;
  uint64_t totalMs = 0;
  uint32_t count = 0;
};

struct PerformanceState {
  TimingStat validate;
  TimingStat render;
  TimingStat frame;
  TimingStat repaint;
  uint32_t lastFrameBytes = 0;
  uint16_t lastFrameWidth = 0;
  uint16_t lastFrameHeight = 0;
  uint32_t lastBytesPerSec = 0;
  unsigned long lastCompletedAtMs = 0;
  String lastSource = "";
  String lastRenderPath = "";
};

enum class TcpOpcode : uint8_t {
  None = 0,
  PushFrame = 1,
  PingStatus = 2,
  ClearImage = 3,
  RepaintImage = 4,
  QueryAvailability = 5
};

enum class TcpCodec : uint8_t {
  None = 0,
  Jpeg = 1,
  Rgb565Le = 2,
  Rgb565LeRle = 3,
  Index8Rle = 4
};

enum class TcpReadStage : uint8_t {
  Header = 0,
  Token = 1,
  FileName = 2,
  Payload = 3
};

struct TcpFrameRequest {
  TcpOpcode opcode = TcpOpcode::None;
  TcpCodec codec = TcpCodec::None;
  uint16_t flags = 0U;
  uint32_t seq = 0U;
  String fileName = "";
  String token = "";
  uint32_t contentLength = 0;
  uint16_t imageWidth = 0;
  uint16_t imageHeight = 0;
  uint16_t paletteCount = 0;
  uint16_t tokenLength = 0U;
  uint16_t fileNameLength = 0U;
};

struct TcpClientState {
  WiFiClient client;
  bool connected = false;
  uint32_t sessionId = 0U;
  int userIndex = -1;
  uint8_t userPriority = 0U;
  bool sinkPayloadOnly = false;
  TcpReadStage stage = TcpReadStage::Header;
  uint8_t headerBuffer[kTcpRequestHeaderSize] = {0};
  size_t headerBytes = 0U;
  TcpFrameRequest request;
  uint8_t *buffer = nullptr;
  uint32_t bytesReceived = 0;
  uint16_t tokenBytesReceived = 0U;
  uint16_t fileNameBytesReceived = 0U;
  unsigned long clientConnectedAtMs = 0;
  unsigned long lastActivityAtMs = 0;
  unsigned long lastFrameAtMs = 0;
  String clientIp = "";
  uint32_t completedFrames = 0;
  uint32_t discardedFrames = 0;
};

struct UserRuntimeState {
  unsigned long lastSeenAtMs = 0;
  String lastProtocol = "";
  String lastIp = "";
};

enum class UploadBreadcrumbStage : uint8_t {
  Idle = 0,
  Receiving = 1,
  Validating = 2,
  Decoding = 3,
  Activating = 4
};

struct UploadCrashBreadcrumb {
  uint32_t magic = 0;
  uint8_t active = 0;
  uint8_t stage = 0;
  uint16_t reserved = 0;
  uint32_t bytes = 0;
  char fileName[kHistoryNameSize] = {0};
  char detail[kHistoryNoteSize] = {0};
};

struct LogEntry {
  unsigned long atMs = 0;
  char level[kLogLevelSize] = {0};
  char message[kLogMessageSize] = {0};
};

struct ImageHistoryEntry {
  unsigned long atMs = 0;
  char status[kHistoryStatusSize] = {0};
  char fileName[kHistoryNameSize] = {0};
  uint32_t bytes = 0;
  uint16_t width = 0;
  uint16_t height = 0;
  char note[kHistoryNoteSize] = {0};
};

WebServer g_server(80);
WiFiServer *g_tcpStreamServer = nullptr;
AppSettings g_settings;
UserAccount g_users[kMaxUsers];
UserRuntimeState g_userRuntime[kMaxUsers];
RuntimeState g_runtime;
FileUploadState g_uploadState;
FirmwareUpdateState g_updateState;
MemoryImageState g_currentImage;
TcpClientState g_tcpClients[kMaxTcpClients];
uint32_t g_nextTcpSessionId = 1U;
PerformanceState g_perf;
LogEntry g_logs[kLogCapacity];
size_t g_logHead = 0;
size_t g_logCount = 0;
ImageHistoryEntry g_history[kHistoryCapacity];
size_t g_historyHead = 0;
size_t g_historyCount = 0;
unsigned long g_lastWifiAttemptMs = 0;
bool g_pendingWifiReconnect = false;
bool g_apConfigMode = false;
String g_apConfigReason = "";
String g_apSsid = "";
String g_apPassword = "";
String g_lastProvisioningRenderKey = "";
String g_runtimeAdminPassword = "";
unsigned long g_pendingRestartAtMs = 0;
bool g_displayReady = false;
bool g_storageReady = false;
bool g_backlightPwmReady = false;
uint8_t g_backlightPercent = kActiveBacklightPercent;
RTC_DATA_ATTR UploadCrashBreadcrumb g_uploadBreadcrumb;

PanelDisplayAdapter *g_display = new PanelDisplayAdapter(kScreenWidth, kScreenHeight);

bool renderImageFromPath(const char *path, bool clearScreen, uint16_t &imageWidth, uint16_t &imageHeight,
                         String *errorMessage, String *hintMessage);
bool renderImageBufferPrepared(const uint8_t *jpegBytes, uint32_t imageBytes, bool clearScreen, uint16_t imageWidth,
                               uint16_t imageHeight, String *errorMessage, String *hintMessage);
bool renderRgb565BufferPrepared(const uint8_t *rgb565Bytes, uint32_t imageBytes, bool clearScreen, uint16_t imageWidth,
                                uint16_t imageHeight, String *errorMessage, String *hintMessage);
bool renderRgb565RleBufferPrepared(const uint8_t *rleBytes, uint32_t imageBytes, bool clearScreen, uint16_t imageWidth,
                                   uint16_t imageHeight, String *errorMessage, String *hintMessage);
bool renderIndex8RleBufferPrepared(const uint8_t *rleBytes, uint32_t imageBytes, bool clearScreen, uint16_t imageWidth,
                                   uint16_t imageHeight, uint16_t paletteCount, String *errorMessage,
                                   String *hintMessage);
void clearLastError();
void clearSelfTestMode();
bool drawSelfTestPattern(const String &patternName);
bool parseBoolArgValue(const String &value);
bool hasAnyHttpUserKey();
bool hasAnyTcpUserKey();
int findUserByHttpKey(const String &token);
int findUserByTcpKey(const String &token);
int authorizeHttpRequest(bool allowAnonymous);
bool isAdminAuthEnabled();
String buildAdminAuthJson(bool authenticated, const String &message = "");
String readAdminPassword();
bool isOperationAuthorized();
void sendAdminUnauthorized();
void markUserActivity(int userIndex, const String &protocol, const String &ip);
bool isTcpClientOnline(TcpClientState &clientState);
int findPrimaryTcpClientIndex();
void updateCurrentImageMetadata();
bool currentImageExists();
bool currentImagePreviewAvailable();
bool isTokenAuthorized(const String &token);
const char *imageFormatLabel(ImageFormat format);
String normalizeUploadFileName(const String &fileName);
UploadProcessResult processIncomingImageBuffer(uint8_t *&jpegBytes, uint32_t jpegSize, const String &fileName,
                                               const String &sourceTag);
UploadProcessResult processIncomingRgb565Buffer(uint8_t *&frameBytes, uint32_t frameSize, uint16_t imageWidth,
                                                uint16_t imageHeight, const String &fileName, const String &sourceTag);
UploadProcessResult processIncomingRgb565RleBuffer(uint8_t *&frameBytes, uint32_t frameSize, uint16_t imageWidth,
                                                   uint16_t imageHeight, const String &fileName, const String &sourceTag);
UploadProcessResult processIncomingIndex8RleBuffer(uint8_t *&frameBytes, uint32_t frameSize, uint16_t imageWidth,
                                                   uint16_t imageHeight, uint16_t paletteCount, const String &fileName,
                                                   const String &sourceTag);
void commitDisplayFrame();
String performClearImageAction(const String &sourceTag);
String performRepaintAction(const String &sourceTag);
void loadSecuritySettings();
void saveSecuritySettings();
String buildSecurityJson();
void handleSecurityGet();
void handleSecurityUpdate();
String buildUsersJson();
void resetTcpClientFrame(TcpClientState &clientState);
String defaultTcpFileName(TcpCodec codec);
void handleCompletedTcpFrame(TcpClientState &clientState);
bool prepareTcpFramePayload(TcpClientState &clientState);
bool canTcpClientRender(const TcpClientState &clientState);
int findTcpClientSlotBySession(uint32_t sessionId);
void closeTcpClient(TcpClientState &clientState, const String &reason, bool sendErrorResponse = false, int code = 500,
                    const String &message = "", const String &hint = "", const String &stage = "tcp");
void restartTcpStreamServer();
void handleTcpStreamServer();
void handleUsersGet();
void handleUsersUpdate();
void handleTcpSessionDisconnect();
void applyBacklightPercent(uint8_t percent);
void restoreActiveBacklight();
bool isImageStandbyDue();
void handleAdminAuthGet();
void handleAdminAuthPost();

const char *uploadStageLabel(const String &stage) {
  return stage.c_str();
}

const char *uploadBreadcrumbStageLabel(UploadBreadcrumbStage stage) {
  switch (stage) {
    case UploadBreadcrumbStage::Receiving:
      return "receiving";
    case UploadBreadcrumbStage::Validating:
      return "validating";
    case UploadBreadcrumbStage::Decoding:
      return "decoding";
    case UploadBreadcrumbStage::Activating:
      return "activating";
    default:
      return "idle";
  }
}

void freeImageMemory(uint8_t *&buffer) {
  if (buffer != nullptr) {
    free(buffer);
    buffer = nullptr;
  }
}

void clearCurrentImageMemory() {
  freeImageMemory(g_currentImage.jpegBytes);
  g_currentImage.jpegSize = 0;
  g_currentImage.width = 0;
  g_currentImage.height = 0;
  g_currentImage.paletteCount = 0;
  g_currentImage.format = ImageFormat::None;
  g_currentImage.fileName = "";
}

void adoptCurrentImageMemory(uint8_t *jpegBytes, uint32_t jpegSize, uint16_t width, uint16_t height, ImageFormat format,
                             const String &fileName, uint16_t paletteCount = 0U) {
  clearCurrentImageMemory();
  g_currentImage.jpegBytes = jpegBytes;
  g_currentImage.jpegSize = jpegSize;
  g_currentImage.width = width;
  g_currentImage.height = height;
  g_currentImage.paletteCount = paletteCount;
  g_currentImage.format = format;
  g_currentImage.fileName = fileName;
}

size_t freeInternalImageMemory() {
  return heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
}

size_t freeExternalImageMemory() {
  return psramFound() ? heap_caps_get_free_size(MALLOC_CAP_SPIRAM) : 0U;
}

size_t largestInternalImageBlock() {
  return heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
}

size_t largestExternalImageBlock() {
  return psramFound() ? heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM) : 0U;
}

size_t totalAvailableImageMemory() {
  return freeInternalImageMemory() + freeExternalImageMemory();
}

size_t largestAvailableImageBlock() {
  const size_t internalBlock = largestInternalImageBlock();
  const size_t externalBlock = largestExternalImageBlock();
  return internalBlock > externalBlock ? internalBlock : externalBlock;
}

void markUploadBreadcrumb(UploadBreadcrumbStage stage, const String &fileName, uint32_t bytes, const String &detail) {
  g_uploadBreadcrumb.magic = kUploadBreadcrumbMagic;
  g_uploadBreadcrumb.active = 1U;
  g_uploadBreadcrumb.stage = static_cast<uint8_t>(stage);
  g_uploadBreadcrumb.bytes = bytes;
  snprintf(g_uploadBreadcrumb.fileName, sizeof(g_uploadBreadcrumb.fileName), "%s", fileName.c_str());
  snprintf(g_uploadBreadcrumb.detail, sizeof(g_uploadBreadcrumb.detail), "%s", detail.c_str());
}

void clearUploadBreadcrumb() {
  g_uploadBreadcrumb = UploadCrashBreadcrumb();
}

String escapeHtml(const String &value) {
  String output;
  output.reserve(value.length() + 16);
  for (size_t i = 0; i < value.length(); ++i) {
    switch (value[i]) {
      case '&':
        output += F("&amp;");
        break;
      case '<':
        output += F("&lt;");
        break;
      case '>':
        output += F("&gt;");
        break;
      case '"':
        output += F("&quot;");
        break;
      case '\'':
        output += F("&#39;");
        break;
      default:
        output += value[i];
        break;
    }
  }
  return output;
}

String escapeJson(const String &value) {
  String output;
  output.reserve(value.length() + 8);
  for (size_t i = 0; i < value.length(); ++i) {
    switch (value[i]) {
      case '\\':
        output += F("\\\\");
        break;
      case '"':
        output += F("\\\"");
        break;
      case '\n':
        output += F("\\n");
        break;
      case '\r':
        output += F("\\r");
        break;
      case '\t':
        output += F("\\t");
        break;
      default:
        output += value[i];
        break;
    }
  }
  return output;
}

String toLowerString(String value) {
  value.toLowerCase();
  return value;
}

bool endsWithIgnoreCase(const String &value, const char *suffix) {
  const String lowerValue = toLowerString(value);
  String lowerSuffix = suffix;
  lowerSuffix.toLowerCase();
  return lowerValue.endsWith(lowerSuffix);
}

void addLog(const char *level, const String &message) {
  LogEntry &entry = g_logs[g_logHead];
  entry.atMs = millis();
  snprintf(entry.level, sizeof(entry.level), "%s", level);
  snprintf(entry.message, sizeof(entry.message), "%s", message.c_str());
  g_logHead = (g_logHead + 1U) % kLogCapacity;
  if (g_logCount < kLogCapacity) {
    ++g_logCount;
  }
  Serial.printf("[%s] %s\n", level, entry.message);
}

void clearLogs() {
  for (size_t i = 0; i < kLogCapacity; ++i) {
    g_logs[i] = LogEntry();
  }
  g_logHead = 0;
  g_logCount = 0;
}

void addHistory(const char *status, const String &fileName, uint32_t bytes, uint16_t width, uint16_t height,
                const String &note) {
  ImageHistoryEntry &entry = g_history[g_historyHead];
  entry.atMs = millis();
  snprintf(entry.status, sizeof(entry.status), "%s", status);
  snprintf(entry.fileName, sizeof(entry.fileName), "%s", fileName.c_str());
  entry.bytes = bytes;
  entry.width = width;
  entry.height = height;
  snprintf(entry.note, sizeof(entry.note), "%s", note.c_str());
  g_historyHead = (g_historyHead + 1U) % kHistoryCapacity;
  if (g_historyCount < kHistoryCapacity) {
    ++g_historyCount;
  }
}

void clearHistory() {
  for (size_t i = 0; i < kHistoryCapacity; ++i) {
    g_history[i] = ImageHistoryEntry();
  }
  g_historyHead = 0;
  g_historyCount = 0;
}

String buildLogsJson(size_t limit = kLogCapacity) {
  if (limit == 0U || limit > g_logCount) {
    limit = g_logCount;
  }

  String json;
  json.reserve(256 + limit * 128);
  json += F("{\"count\":");
  json += String(g_logCount);
  json += F(",\"items\":[");

  const size_t start = (g_logCount >= limit) ? (g_logCount - limit) : 0U;
  for (size_t i = start; i < g_logCount; ++i) {
    const size_t index = (g_logHead + kLogCapacity - g_logCount + i) % kLogCapacity;
    const LogEntry &entry = g_logs[index];
    if (i != start) {
      json += ',';
    }
    json += F("{\"atSec\":");
    json += String(entry.atMs / 1000UL);
    json += F(",\"level\":\"");
    json += escapeJson(String(entry.level));
    json += F("\",\"message\":\"");
    json += escapeJson(String(entry.message));
    json += F("\"}");
  }

  json += F("]}");
  return json;
}

String buildHistoryJson(size_t limit = kHistoryCapacity) {
  if (limit == 0U || limit > g_historyCount) {
    limit = g_historyCount;
  }

  String json;
  json.reserve(256 + limit * 160);
  json += F("{\"count\":");
  json += String(g_historyCount);
  json += F(",\"items\":[");

  const size_t start = (g_historyCount >= limit) ? (g_historyCount - limit) : 0U;
  for (size_t i = start; i < g_historyCount; ++i) {
    const size_t index = (g_historyHead + kHistoryCapacity - g_historyCount + i) % kHistoryCapacity;
    const ImageHistoryEntry &entry = g_history[index];
    if (i != start) {
      json += ',';
    }
    json += F("{\"atSec\":");
    json += String(entry.atMs / 1000UL);
    json += F(",\"status\":\"");
    json += escapeJson(String(entry.status));
    json += F("\",\"fileName\":\"");
    json += escapeJson(String(entry.fileName));
    json += F("\",\"bytes\":");
    json += String(entry.bytes);
    json += F(",\"width\":");
    json += String(entry.width);
    json += F(",\"height\":");
    json += String(entry.height);
    json += F(",\"note\":\"");
    json += escapeJson(String(entry.note));
    json += F("\"}");
  }

  json += F("]}");
  return json;
}

String currentIpText() {
  if (WiFi.isConnected()) {
    return WiFi.localIP().toString();
  }
  if (g_apConfigMode) {
    const IPAddress apIp = WiFi.softAPIP();
    if (apIp[0] == 0U && apIp[1] == 0U && apIp[2] == 0U && apIp[3] == 0U) {
      return String("192.168.4.1");
    }
    return apIp.toString();
  }
  return String("not connected");
}

String configuredWifiSsidText() {
  return g_settings.wifiSsid.isEmpty() ? String("(not configured)") : g_settings.wifiSsid;
}

bool hasWifiCredentials() {
  return !g_settings.wifiSsid.isEmpty();
}

String randomAlphaNumeric(size_t length) {
  static constexpr char kAlphabet[] = "ABCDEFGHJKLMNPQRSTUVWXYZabcdefghijkmnopqrstuvwxyz23456789";
  String value;
  value.reserve(length);
  for (size_t i = 0; i < length; ++i) {
    const uint32_t index = esp_random() % (sizeof(kAlphabet) - 1U);
    value += kAlphabet[index];
  }
  return value;
}

String randomDigits(size_t length) {
  String value;
  value.reserve(length);
  for (size_t i = 0; i < length; ++i) {
    value += static_cast<char>('0' + (esp_random() % 10U));
  }
  return value;
}

String spacedDisplayText(const String &text) {
  String spaced;
  if (text.isEmpty()) {
    return spaced;
  }
  spaced.reserve(text.length() * 2U);
  for (size_t i = 0; i < text.length(); ++i) {
    if (i > 0U) {
      spaced += ' ';
    }
    spaced += text[i];
  }
  return spaced;
}

String activeAdminPassword() {
  return g_settings.adminPassword.isEmpty() ? g_runtimeAdminPassword : g_settings.adminPassword;
}

String visibleAdminPassword() {
  return isAdminAuthEnabled() ? activeAdminPassword() : String("");
}

String wifiLinkModeText() {
  if (WiFi.isConnected()) {
    return String("sta");
  }
  return g_apConfigMode ? String("ap_config") : String("offline");
}

String baseUrl() {
  if (!WiFi.isConnected() && !g_apConfigMode) {
    return String("http://<device-ip>");
  }
  return String("http://") + currentIpText();
}

String activeHostnameText() {
  return g_settings.wifiHostname.isEmpty() ? String(kDefaultWifiHostname) : g_settings.wifiHostname;
}

String formatBytes(uint32_t bytes) {
  if (bytes >= 1024U * 1024U) {
    return String(static_cast<float>(bytes) / 1024.0F / 1024.0F, 2) + " MB";
  }
  if (bytes >= 1024U) {
    return String(static_cast<float>(bytes) / 1024.0F, 1) + " KB";
  }
  return String(bytes) + " B";
}

uint32_t panelTotalPixelsPerFrame() {
  return static_cast<uint32_t>(kScreenWidth + kPanelHsyncFrontPorch + kPanelHsyncPulseWidth + kPanelHsyncBackPorch) *
         static_cast<uint32_t>(kScreenHeight + kPanelVsyncFrontPorch + kPanelVsyncPulseWidth + kPanelVsyncBackPorch);
}

uint32_t panelRefreshHzX100() {
  const uint32_t totalPixels = panelTotalPixelsPerFrame();
  if (totalPixels == 0U) {
    return 0U;
  }
  return static_cast<uint32_t>((static_cast<uint64_t>(kPanelPixelClockHz) * 100ULL) / totalPixels);
}

void recordTimingStat(TimingStat &stat, uint32_t elapsedMs) {
  stat.lastMs = elapsedMs;
  if (elapsedMs > stat.maxMs) {
    stat.maxMs = elapsedMs;
  }
  stat.totalMs += elapsedMs;
  stat.count += 1U;
}

uint32_t averageTimingStatMs(const TimingStat &stat) {
  if (stat.count == 0U) {
    return 0U;
  }
  return static_cast<uint32_t>(stat.totalMs / stat.count);
}

void recordFramePerformance(const String &sourceTag, uint32_t bytes, uint16_t width, uint16_t height, uint32_t validateMs,
                            uint32_t renderMs, uint32_t totalMs) {
  recordTimingStat(g_perf.validate, validateMs);
  recordTimingStat(g_perf.render, renderMs);
  recordTimingStat(g_perf.frame, totalMs);
  g_perf.lastFrameBytes = bytes;
  g_perf.lastFrameWidth = width;
  g_perf.lastFrameHeight = height;
  g_perf.lastSource = sourceTag;
  g_perf.lastCompletedAtMs = millis();
  g_perf.lastBytesPerSec = totalMs == 0U ? 0U : static_cast<uint32_t>((static_cast<uint64_t>(bytes) * 1000ULL) / totalMs);
}

void commitDisplayFrame() {
  if (!g_displayReady) {
    return;
  }
  g_display->flush(true);
}

bool copyFullFrameToDisplay(const uint16_t *sourcePixels, size_t sourceBytes, String *errorMessage = nullptr,
                            String *hintMessage = nullptr) {
  if (!g_displayReady || sourcePixels == nullptr || sourceBytes == 0U) {
    if (errorMessage != nullptr) {
      *errorMessage = "image data not available";
    }
    if (hintMessage != nullptr) {
      *hintMessage = "push a new frame";
    }
    return false;
  }

  uint16_t *framebuffer = g_display->getFramebuffer();
  if (framebuffer == nullptr) {
    if (errorMessage != nullptr) {
      *errorMessage = "display framebuffer unavailable";
    }
    if (hintMessage != nullptr) {
      *hintMessage = "restart the device and retry";
    }
    return false;
  }

  memcpy(framebuffer, sourcePixels, sourceBytes);
  commitDisplayFrame();
  return true;
}

String formatDurationSeconds(uint32_t seconds) {
  const uint32_t hours = seconds / 3600U;
  const uint32_t minutes = (seconds % 3600U) / 60U;
  const uint32_t remainSeconds = seconds % 60U;

  String output;
  if (hours > 0U) {
    output += String(hours) + "h ";
  }
  if (minutes > 0U || hours > 0U) {
    output += String(minutes) + "m ";
  }
  output += String(remainSeconds) + "s";
  output.trim();
  return output;
}

String color565ToHex(uint16_t color) {
  const uint8_t red = ((color >> 11) & 0x1F) * 255 / 31;
  const uint8_t green = ((color >> 5) & 0x3F) * 255 / 63;
  const uint8_t blue = (color & 0x1F) * 255 / 31;
  char buffer[8];
  snprintf(buffer, sizeof(buffer), "#%02X%02X%02X", red, green, blue);
  return String(buffer);
}

uint16_t hexToColor565(const String &hex) {
  if (hex.length() != 7 || hex[0] != '#') {
    return g_settings.backgroundColor;
  }

  const uint32_t value = strtoul(hex.c_str() + 1, nullptr, 16);
  const uint8_t red = (value >> 16) & 0xFF;
  const uint8_t green = (value >> 8) & 0xFF;
  const uint8_t blue = value & 0xFF;
  return g_display->color565(red, green, blue);
}

const __FlashStringHelper *screenModeLabel(ScreenMode mode) {
  switch (mode) {
    case ScreenMode::Boot:
      return F("boot");
    case ScreenMode::Provisioning:
      return F("ap_config");
    case ScreenMode::WaitingImage:
      return F("waiting");
    case ScreenMode::ShowingImage:
      return F("displaying");
    case ScreenMode::TimedOut:
      return F("timed_out");
    case ScreenMode::Standby:
      return F("standby");
    case ScreenMode::Error:
      return F("error");
    case ScreenMode::UpdatingFirmware:
      return F("updating");
    case ScreenMode::SelfTest:
      return F("self_test");
  }
  return F("unknown");
}

String uploadAgeText() {
  if (g_runtime.lastImageAtMs == 0) {
    return String("never");
  }
  const uint32_t ageSec = static_cast<uint32_t>((millis() - g_runtime.lastImageAtMs) / 1000UL);
  return formatDurationSeconds(ageSec);
}

String timeoutPolicyText() {
  if (g_settings.imageTimeoutSec == 0U) {
    return String("disabled");
  }
  return formatDurationSeconds(g_settings.imageTimeoutSec) +
         (g_settings.keepImageOnTimeout ? " / keep image" : " / timeout screen");
}

String normalizedWifiHostname(const String &value) {
  String host = value;
  host.trim();
  if (host.isEmpty()) {
    host = kDefaultWifiHostname;
  }

  String normalized;
  normalized.reserve(32);
  for (size_t i = 0; i < host.length() && normalized.length() < 32; ++i) {
    const char c = host[i];
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-') {
      normalized += c;
    } else if (c == ' ' || c == '_' || c == '.') {
      normalized += '-';
    }
  }

  while (normalized.startsWith("-")) {
    normalized.remove(0, 1);
  }
  while (normalized.endsWith("-")) {
    normalized.remove(normalized.length() - 1, 1);
  }
  if (normalized.isEmpty()) {
    normalized = kDefaultWifiHostname;
  }
  return normalized;
}

String decodePersistedValue(String value) {
  value.replace("\\n", "\n");
  value.replace("\\r", "\r");
  value.replace("\\\\", "\\");
  return value;
}

String encodePersistedValue(String value) {
  value.replace("\\", "\\\\");
  value.replace("\r", "\\r");
  value.replace("\n", "\\n");
  return value;
}

uint8_t normalizeWifiTxPowerQuarterDbm(int value) {
  if (value < 8) {
    value = 8;
  }
  if (value > 84) {
    value = 84;
  }
  return static_cast<uint8_t>(value);
}

String wifiPowerSaveCode(bool enabled) {
  return enabled ? String("min_modem") : String("off");
}

bool parseWifiPowerSave(const String &value) {
  return value.equalsIgnoreCase("min_modem") || value.equalsIgnoreCase("on") || value == "1" ||
         value.equalsIgnoreCase("true");
}

String wifiTxPowerText(uint8_t quarterDbm) {
  return String(static_cast<float>(quarterDbm) / 4.0f, 1) + " dBm";
}

String standbyActionCode(StandbyAction action) {
  switch (action) {
    case StandbyAction::BacklightOff:
      return String("backlight_off");
    case StandbyAction::Dim:
    default:
      return String("dim");
  }
}

String standbyActionLabel(StandbyAction action) {
  switch (action) {
    case StandbyAction::BacklightOff:
      return String("backlight off");
    case StandbyAction::Dim:
    default:
      return String("dim backlight");
  }
}

StandbyAction parseStandbyAction(const String &value) {
  if (value.equalsIgnoreCase("backlight_off") || value.equalsIgnoreCase("off") || value == "1") {
    return StandbyAction::BacklightOff;
  }
  return StandbyAction::Dim;
}

String standbyPolicyText() {
  if (g_settings.standbyTimeoutSec == 0U) {
    return String("disabled");
  }
  return formatDurationSeconds(g_settings.standbyTimeoutSec) + " / " + standbyActionLabel(g_settings.standbyAction);
}

bool isAsciiRenderableText(const String &text) {
  for (size_t i = 0; i < text.length(); ++i) {
    const unsigned char c = static_cast<unsigned char>(text[i]);
    if (c == '\n' || c == '\r' || c == '\t') {
      continue;
    }
    if (c < 32U || c > 126U) {
      return false;
    }
  }
  return true;
}

String screenSafeText(const String &text, const String &fallback) {
  return isAsciiRenderableText(text) ? text : fallback;
}

String tcpLowerPriorityModeLabel() {
  return g_settings.tcpDiscardLowerPriorityFrames ? String("discard") : String("reject");
}

String userDisplayName(int index) {
  if (index >= 0 && index < static_cast<int>(kMaxUsers) && !g_users[index].name.isEmpty()) {
    return g_users[index].name;
  }
  return String("user-") + String(index + 1);
}

size_t userOnlineSessionCount(int userIndex) {
  if (userIndex < 0 || userIndex >= static_cast<int>(kMaxUsers)) {
    return 0U;
  }
  size_t count = 0U;
  for (size_t i = 0; i < kMaxTcpClients; ++i) {
    if (isTcpClientOnline(g_tcpClients[i]) && g_tcpClients[i].userIndex == userIndex) {
      count += 1U;
    }
  }
  return count;
}

bool isUserActive(int userIndex) {
  const int primaryIndex = findPrimaryTcpClientIndex();
  return primaryIndex >= 0 && g_tcpClients[primaryIndex].userIndex == userIndex;
}

const char *tcpReadStageLabel(TcpReadStage stage) {
  switch (stage) {
    case TcpReadStage::Header:
      return "header";
    case TcpReadStage::Token:
      return "token";
    case TcpReadStage::FileName:
      return "file_name";
    case TcpReadStage::Payload:
      return "payload";
    default:
      return "unknown";
  }
}

String normalizeUploadFileName(const String &fileName) {
  return fileName.isEmpty() ? String("image.jpg") : fileName;
}

String defaultTcpFileName(TcpCodec codec) {
  switch (codec) {
    case TcpCodec::Rgb565Le:
      return String("stream.rgb565");
    case TcpCodec::Rgb565LeRle:
      return String("stream.rle565");
    case TcpCodec::Index8Rle:
      return String("stream.rle8");
    case TcpCodec::Jpeg:
    default:
      return String("stream.jpg");
  }
}

const char *imageFormatLabel(ImageFormat format) {
  switch (format) {
    case ImageFormat::Jpeg:
      return "jpeg";
    case ImageFormat::Rgb565Le:
      return "rgb565le";
    case ImageFormat::Rgb565LeRle:
      return "rgb565le_rle";
    case ImageFormat::Index8Rle:
      return "index8_rle";
    default:
      return "none";
  }
}

bool currentImagePreviewAvailable() {
  return currentImageExists() && g_currentImage.format == ImageFormat::Jpeg;
}

bool hasAcceptedJpegExtension(const String &fileName) {
  return endsWithIgnoreCase(fileName, ".jpg") || endsWithIgnoreCase(fileName, ".jpeg");
}

bool hasAcceptedJpegMime(const String &mimeType) {
  const String lowerMime = toLowerString(mimeType);
  return lowerMime == "image/jpeg" || lowerMime == "image/jpg" || lowerMime == "image/pjpeg";
}

bool hasAcceptedRgb565Mime(const String &mimeType) {
  const String lowerMime = toLowerString(mimeType);
  return lowerMime == "application/x-rgb565" || lowerMime == "application/x-rgb565le" ||
         lowerMime == "image/x-rgb565" || lowerMime == "image/x-rgb565le";
}

bool hasAcceptedRgb565RleMime(const String &mimeType) {
  const String lowerMime = toLowerString(mimeType);
  return lowerMime == "application/x-rgb565le-rle" || lowerMime == "image/x-rgb565le-rle";
}

bool hasAcceptedIndex8RleMime(const String &mimeType) {
  const String lowerMime = toLowerString(mimeType);
  return lowerMime == "application/x-index8-rle" || lowerMime == "image/x-index8-rle";
}

struct BufferReader {
  const uint8_t *data = nullptr;
  size_t size = 0;
  size_t position = 0;
};

bool readByte(BufferReader &reader, uint8_t &value) {
  if (reader.position >= reader.size || reader.data == nullptr) {
    return false;
  }
  value = reader.data[reader.position++];
  return true;
}

bool readBigEndian16(BufferReader &reader, uint16_t &value) {
  uint8_t high = 0;
  uint8_t low = 0;
  if (!readByte(reader, high) || !readByte(reader, low)) {
    return false;
  }
  value = static_cast<uint16_t>((static_cast<uint16_t>(high) << 8) | low);
  return true;
}

bool skipBytes(BufferReader &reader, size_t count) {
  if ((reader.position + count) > reader.size) {
    return false;
  }
  reader.position += count;
  return true;
}

bool isSofMarker(uint8_t marker) {
  switch (marker) {
    case 0xC0:
    case 0xC1:
    case 0xC2:
    case 0xC3:
    case 0xC5:
    case 0xC6:
    case 0xC7:
    case 0xC9:
    case 0xCA:
    case 0xCB:
    case 0xCD:
    case 0xCE:
    case 0xCF:
      return true;
    default:
      return false;
  }
}

ImageValidationResult validateJpegBytes(const uint8_t *data, size_t size) {
  ImageValidationResult result;

  if (data == nullptr || size == 0U) {
    result.message = "image data missing";
    result.hint = "upload the image again";
    return result;
  }

  result.fileBytes = static_cast<uint32_t>(size);
  if (result.fileBytes < 32U) {
    result.message = "file too small to be a JPEG";
    result.hint = "send a complete baseline JPEG file";
    return result;
  }

  BufferReader reader;
  reader.data = data;
  reader.size = size;
  reader.position = 0U;
  uint8_t soi0 = 0;
  uint8_t soi1 = 0;
  if (!readByte(reader, soi0) || !readByte(reader, soi1) || soi0 != 0xFF || soi1 != 0xD8) {
    result.message = "not a JPEG file";
    result.hint = "only baseline JPEG is accepted";
    return result;
  }

  if (data[size - 2U] != 0xFF || data[size - 1U] != 0xD9) {
    result.message = "jpeg end marker missing";
    result.hint = "the upload may be truncated";
    return result;
  }

  bool foundSof = false;
  bool foundSos = false;

  while (reader.position < reader.size) {
    uint8_t prefix = 0;
    if (!readByte(reader, prefix)) {
      break;
    }

    if (prefix != 0xFF) {
      continue;
    }

    uint8_t marker = 0;
    do {
      if (!readByte(reader, marker)) {
        result.message = "unexpected end of JPEG header";
        result.hint = "send a complete baseline JPEG";
        return result;
      }
    } while (marker == 0xFF);

    if (marker == 0xD9) {
      break;
    }

    if (marker == 0xDA) {
      foundSos = true;
      break;
    }

    if (marker == 0x01 || (marker >= 0xD0 && marker <= 0xD7)) {
      continue;
    }

    if (marker == 0x00) {
      result.message = "invalid jpeg marker stuffing";
      result.hint = "send a standard baseline JPEG";
      return result;
    }

    uint16_t segmentLength = 0;
    if (!readBigEndian16(reader, segmentLength) || segmentLength < 2U) {
      result.message = "invalid jpeg segment length";
      result.hint = "send a standard baseline JPEG";
      return result;
    }

    size_t payloadLength = static_cast<size_t>(segmentLength - 2U);
    if (isSofMarker(marker)) {
      if (payloadLength < 6U) {
        result.message = "invalid jpeg frame header";
        result.hint = "send a complete baseline JPEG";
        return result;
      }

      uint8_t precision = 0;
      uint16_t height = 0;
      uint16_t width = 0;
      uint8_t components = 0;
      if (!readByte(reader, precision) || !readBigEndian16(reader, height) || !readBigEndian16(reader, width) ||
          !readByte(reader, components)) {
        result.message = "invalid jpeg frame payload";
        result.hint = "send a complete baseline JPEG";
        return result;
      }
      payloadLength -= 6U;

      if (precision != 8U) {
        result.message = "unsupported jpeg precision";
        result.hint = "only 8-bit baseline JPEG is accepted";
        return result;
      }

      if (width == 0U || height == 0U) {
        result.message = "invalid jpeg dimensions";
        result.hint = "image width and height must be non-zero";
        return result;
      }

      if (width > kMaxAcceptedJpegDimension || height > kMaxAcceptedJpegDimension) {
        result.message = "jpeg dimensions exceed hard safety limit";
        result.hint = "keep width and height within 8192 pixels";
        return result;
      }

      if (width > g_settings.maxImageWidth || height > g_settings.maxImageHeight) {
        result.message = "jpeg dimensions exceed configured limit";
        result.hint = String("configured max is ") + String(g_settings.maxImageWidth) + "x" +
                      String(g_settings.maxImageHeight);
        return result;
      }

      if ((static_cast<uint32_t>(width) * static_cast<uint32_t>(height)) > g_settings.maxImagePixels) {
        result.message = "jpeg pixel count exceeds configured limit";
        result.hint = String("configured pixel limit is ") + String(g_settings.maxImagePixels);
        return result;
      }

      if (components != 1U && components != 3U) {
        result.message = "unsupported jpeg color model";
        result.hint = "use grayscale or RGB baseline JPEG";
        return result;
      }

      if (marker != 0xC0) {
        result.message = (marker == 0xC2) ? "progressive JPEG is not supported" : "unsupported jpeg encoding";
        result.hint = "re-export as baseline JPEG";
        return result;
      }

      if (payloadLength < static_cast<size_t>(components) * 3U) {
        result.message = "invalid jpeg component table";
        result.hint = "send a complete baseline JPEG";
        return result;
      }

      if (!skipBytes(reader, payloadLength)) {
        result.message = "failed to skip jpeg component table";
        result.hint = "send the image again";
        return result;
      }

      foundSof = true;
      result.width = width;
      result.height = height;
      result.components = components;
      continue;
    }

    if (!skipBytes(reader, payloadLength)) {
      result.message = "invalid jpeg segment payload";
      result.hint = "send a standard baseline JPEG";
      return result;
    }
  }

  if (!foundSof) {
    result.message = "jpeg frame header not found";
    result.hint = "send a baseline JPEG image";
    return result;
  }

  if (!foundSos) {
    result.message = "jpeg scan header missing";
    result.hint = "send a complete baseline JPEG";
    return result;
  }

  result.ok = true;
  return result;
}

bool currentImageExists() {
  return g_currentImage.jpegBytes != nullptr && g_currentImage.jpegSize > 0U && g_currentImage.format != ImageFormat::None;
}

bool hasAnyHttpUserKey() {
  for (size_t i = 0; i < kMaxUsers; ++i) {
    if (g_users[i].enabled && !g_users[i].httpKey.isEmpty()) {
      return true;
    }
  }
  return false;
}

bool hasAnyTcpUserKey() {
  for (size_t i = 0; i < kMaxUsers; ++i) {
    if (g_users[i].enabled && !g_users[i].tcpKey.isEmpty()) {
      return true;
    }
  }
  return false;
}

int findUserByHttpKey(const String &token) {
  if (token.isEmpty()) {
    return -1;
  }
  for (size_t i = 0; i < kMaxUsers; ++i) {
    if (g_users[i].enabled && !g_users[i].httpKey.isEmpty() && g_users[i].httpKey == token) {
      return static_cast<int>(i);
    }
  }
  return -1;
}

int findUserByTcpKey(const String &token) {
  if (token.isEmpty()) {
    return -1;
  }
  for (size_t i = 0; i < kMaxUsers; ++i) {
    if (g_users[i].enabled && !g_users[i].tcpKey.isEmpty() && g_users[i].tcpKey == token) {
      return static_cast<int>(i);
    }
  }
  return -1;
}

void markUserActivity(int userIndex, const String &protocol, const String &ip) {
  if (userIndex < 0 || userIndex >= static_cast<int>(kMaxUsers)) {
    return;
  }
  g_userRuntime[userIndex].lastSeenAtMs = millis();
  g_userRuntime[userIndex].lastProtocol = protocol;
  g_userRuntime[userIndex].lastIp = ip;
}

int authorizeHttpRequest(bool allowAnonymous = false) {
  String token = "";
  if (g_server.hasHeader(kUploadTokenHeader)) {
    token = g_server.header(kUploadTokenHeader);
  } else if (g_server.hasArg("token")) {
    token = g_server.arg("token");
  }

  const int userIndex = findUserByHttpKey(token);
  if (userIndex >= 0) {
    markUserActivity(userIndex, "http", g_server.client().remoteIP().toString());
    return userIndex;
  }

  if (!hasAnyHttpUserKey() && allowAnonymous) {
    return -1;
  }
  return -2;
}

bool isAdminAuthEnabled() {
  return !g_apConfigMode && !g_settings.adminPassword.isEmpty();
}

String buildAdminAuthJson(bool authenticated, const String &message) {
  String body;
  body.reserve(192);
  body += F("{\"ok\":");
  body += authenticated ? "true" : "false";
  body += F(",\"required\":");
  body += isAdminAuthEnabled() ? "true" : "false";
  body += F(",\"authenticated\":");
  body += authenticated ? "true" : "false";
  body += F(",\"projectName\":\"");
  body += escapeJson(String(kProjectName));
  body += F("\",\"message\":\"");
  body += escapeJson(message);
  body += F("\"}");
  return body;
}

String readAdminPassword() {
  if (g_server.hasHeader(kAdminPasswordHeader)) {
    return g_server.header(kAdminPasswordHeader);
  }
  if (g_server.hasArg("adminPassword")) {
    return g_server.arg("adminPassword");
  }
  if (g_server.hasArg("password")) {
    return g_server.arg("password");
  }
  return String();
}

bool isOperationAuthorized() {
  if (!isAdminAuthEnabled()) {
    return true;
  }
  return readAdminPassword() == activeAdminPassword();
}

void sendAdminUnauthorized() {
  g_server.sendHeader("Cache-Control", "no-store");
  g_server.sendHeader("X-Admin-Auth", "required");
  g_server.send(401, "application/json", buildAdminAuthJson(false, "admin password required or invalid"));
}

bool isTokenAuthorized(const String &token) {
  if (!hasAnyTcpUserKey()) {
    return true;
  }
  return findUserByTcpKey(token) >= 0;
}

void setStatus(const String &message) {
  if (g_runtime.statusMessage == message) {
    return;
  }
  g_runtime.statusMessage = message;
  Serial.println(message);
}

String sanitizeDisplayText(const String &text) {
  String safeText;
  safeText.reserve(text.length());
  for (size_t i = 0; i < text.length(); ++i) {
    const unsigned char c = static_cast<unsigned char>(text[i]);
    if (c == '\n' || c == '\r' || c == '\t' || (c >= 32U && c <= 126U)) {
      safeText += static_cast<char>(c);
    } else {
      safeText += '?';
    }
  }
  return safeText;
}

struct DisplayTextMetrics {
  int16_t x1 = 0;
  int16_t y1 = 0;
  int16_t width = 0;
  int16_t height = 0;
  int16_t lineAdvance = 0;
};

enum class DisplayTextStyle : uint8_t {
  Body,
  Title
};

const GFXfont *displayFontForStyle(DisplayTextStyle style, uint8_t size) {
  if (style == DisplayTextStyle::Title && size <= 2U) {
    return &FreeSerifBoldItalic12pt7b;
  }
  return &FreeSansBold10pt7b;
}

uint8_t displayScaleForStyle(DisplayTextStyle style, uint8_t size) {
  if (style == DisplayTextStyle::Title) {
    return (size >= 2U) ? 1U : 1U;
  }
  return (size >= 3U) ? 2U : 1U;
}

void applyDisplayFont(uint8_t size, DisplayTextStyle style = DisplayTextStyle::Body) {
  g_display->setFont(displayFontForStyle(style, size));
  g_display->setTextSize(displayScaleForStyle(style, size));
}

int16_t textLineHeight(uint8_t size, DisplayTextStyle style = DisplayTextStyle::Body) {
  const GFXfont *font = displayFontForStyle(style, size);
  const uint8_t scale = displayScaleForStyle(style, size);
  if (font != nullptr) {
    return static_cast<int16_t>(pgm_read_byte(&font->yAdvance)) * scale + 4;
  }
  return static_cast<int16_t>(scale) * 12 + 4;
}

DisplayTextMetrics measureDisplayText(const String &text, uint8_t size, DisplayTextStyle style = DisplayTextStyle::Body) {
  DisplayTextMetrics metrics;
  metrics.lineAdvance = textLineHeight(size, style);

  if (!g_displayReady || text.isEmpty()) {
    return metrics;
  }

  applyDisplayFont(size, style);
  int16_t x1 = 0;
  int16_t y1 = 0;
  uint16_t width = 0;
  uint16_t height = 0;
  g_display->getTextBounds(text, 0, 0, &x1, &y1, &width, &height);
  metrics.x1 = x1;
  metrics.y1 = y1;
  metrics.width = static_cast<int16_t>(width);
  metrics.height = static_cast<int16_t>(height);
  return metrics;
}

int16_t measureTextWidth(const String &text, uint8_t size, DisplayTextStyle style = DisplayTextStyle::Body) {
  return measureDisplayText(text, size, style).width;
}

String trimTextToWidth(const String &text, uint8_t size, int16_t maxWidth, bool appendEllipsis,
                       DisplayTextStyle style = DisplayTextStyle::Body) {
  if (text.isEmpty() || maxWidth <= 0) {
    return "";
  }

  if (measureTextWidth(text, size, style) <= maxWidth) {
    return text;
  }

  const String ellipsis = "...";
  String candidate = text;
  while (!candidate.isEmpty()) {
    candidate.remove(candidate.length() - 1);
    const String probe = appendEllipsis ? (candidate + ellipsis) : candidate;
    if (measureTextWidth(probe, size, style) <= maxWidth) {
      return probe;
    }
  }
  return appendEllipsis ? ellipsis : "";
}

size_t wrapTextToLines(const String &text, uint8_t size, int16_t maxWidth, String *lines, size_t maxLines,
                       DisplayTextStyle style = DisplayTextStyle::Body) {
  if (lines == nullptr || maxLines == 0U) {
    return 0U;
  }

  const String safeText = sanitizeDisplayText(text);
  const int safeLength = safeText.length();
  size_t lineCount = 0U;
  bool truncated = false;
  int start = 0;
  while (start <= safeLength && lineCount < maxLines) {
    int newline = safeText.indexOf('\n', start);
    if (newline < 0) {
      newline = safeLength;
    }

    String segment = safeText.substring(start, newline);
    segment.trim();
    if (segment.isEmpty()) {
      lines[lineCount++] = "";
      start = newline + 1;
      continue;
    }

    while (!segment.isEmpty() && lineCount < maxLines) {
      if (measureTextWidth(segment, size, style) <= maxWidth) {
        lines[lineCount++] = segment;
        segment = "";
        continue;
      }

      int split = segment.length();
      while (split > 0 && measureTextWidth(segment.substring(0, split), size, style) > maxWidth) {
        --split;
      }

      if (split <= 0) {
        lines[lineCount++] = trimTextToWidth(segment, size, maxWidth, true, style);
        segment = "";
        continue;
      }

      int preferredSplit = split;
      while (preferredSplit > 0 && segment[preferredSplit - 1] != ' ') {
        --preferredSplit;
      }
      if (preferredSplit > 0) {
        split = preferredSplit;
      }

      String line = segment.substring(0, split);
      line.trim();
      if (line.isEmpty()) {
        lines[lineCount++] = trimTextToWidth(segment, size, maxWidth, true, style);
        segment = "";
      } else {
        lines[lineCount++] = line;
        segment = segment.substring(split);
        segment.trim();
      }
    }

    if (!segment.isEmpty()) {
      truncated = true;
      break;
    }

    start = newline + 1;
  }

  if (start <= safeLength && start < safeLength) {
    truncated = true;
  }

  if (truncated && lineCount > 0U) {
    lines[lineCount - 1] = trimTextToWidth(lines[lineCount - 1], size, maxWidth, true, style);
  }
  return lineCount;
}

void drawTextLines(int16_t x, int16_t y, const String &text, uint8_t size, uint16_t color, uint16_t backgroundColor,
                   DisplayTextStyle style = DisplayTextStyle::Body) {
  if (!g_displayReady) {
    return;
  }

  const String safeText = sanitizeDisplayText(text);
  g_display->setTextWrap(false);
  applyDisplayFont(size, style);
  g_display->setTextColor(color);

  int16_t cursorY = y;
  int16_t start = 0;
  while (start <= static_cast<int16_t>(safeText.length())) {
    int16_t newline = safeText.indexOf('\n', start);
    if (newline < 0) {
      newline = safeText.length();
    }
    const String line = safeText.substring(start, newline);
    const DisplayTextMetrics metrics = measureDisplayText(line, size, style);
    const int16_t cursorX = x - metrics.x1;
    const int16_t baselineY = cursorY - metrics.y1;
    g_display->setCursor(cursorX, baselineY);
    g_display->print(line);
    cursorY += textLineHeight(size, style);
    start = newline + 1;
  }
}

void drawTextBlock(int16_t x, int16_t y, int16_t width, int16_t height, const String &text, uint8_t size,
                   uint16_t color, uint16_t backgroundColor, bool centerHorizontally = false,
                   bool centerVertically = false, DisplayTextStyle style = DisplayTextStyle::Body) {
  if (!g_displayReady || width <= 0 || height <= 0) {
    return;
  }

  const int16_t lineHeight = textLineHeight(size, style);
  size_t maxLines = static_cast<size_t>(height / lineHeight);
  if (maxLines == 0U) {
    maxLines = 1U;
  }
  if (maxLines > 12U) {
    maxLines = 12U;
  }

  String lines[12];
  const size_t lineCount = wrapTextToLines(text, size, width, lines, maxLines, style);
  if (lineCount == 0U) {
    return;
  }

  const int16_t blockHeight = static_cast<int16_t>(lineCount) * lineHeight - 4;
  int16_t cursorY = y;
  if (centerVertically && blockHeight < height) {
    cursorY = y + (height - blockHeight) / 2;
  }

  g_display->setTextWrap(false);
  applyDisplayFont(size, style);
  g_display->setTextColor(color);

  for (size_t i = 0; i < lineCount; ++i) {
    const DisplayTextMetrics metrics = measureDisplayText(lines[i], size, style);
    int16_t cursorX = x - metrics.x1;
    if (centerHorizontally) {
      if (metrics.width < width) {
        cursorX = x + (width - metrics.width) / 2 - metrics.x1;
      }
    }
    const int16_t baselineY = cursorY - metrics.y1;
    g_display->setCursor(cursorX, baselineY);
    g_display->print(lines[i]);
    cursorY += lineHeight;
  }
}

void drawFooterLine(const String &text, uint16_t backgroundColor) {
  if (!g_displayReady) {
    return;
  }

  g_display->fillRect(0, kScreenHeight - kFooterHeight, kScreenWidth, kFooterHeight, backgroundColor);
  drawTextBlock(24, kScreenHeight - kFooterHeight, kScreenWidth - 48, kFooterHeight, text, 2, WHITE,
                backgroundColor, false, true);
}

void applyBacklightPercent(uint8_t percent) {
  if (percent > 100U) {
    percent = 100U;
  }
  g_backlightPercent = percent;

  if (g_backlightPwmReady) {
    const uint32_t maxDuty = (1UL << kBacklightPwmResolutionBits) - 1UL;
    const uint32_t duty = (static_cast<uint32_t>(percent) * maxDuty) / 100UL;
    ledcWrite(kBacklightPin, duty);
    return;
  }

  digitalWrite(kBacklightPin, percent == 0U ? LOW : HIGH);
}

void restoreActiveBacklight() {
  applyBacklightPercent(kActiveBacklightPercent);
}

void applyStandbyBacklight() {
  if (g_settings.standbyAction == StandbyAction::BacklightOff) {
    applyBacklightPercent(0U);
    return;
  }
  applyBacklightPercent(kStandbyBacklightPercent);
}

void logStandbyClearedByFreshFrame(const String &sourceTag) {
  if (!g_runtime.standbyActive) {
    return;
  }
  addLog("info", String("standby cleared: fresh frame via ") + sourceTag);
}

void drawStatusScreen(const String &title, const String &message, const String &detail, uint16_t accentColor) {
  if (!g_displayReady) {
    return;
  }
  restoreActiveBacklight();

  const uint16_t pageColor = g_display->color565(14, 23, 38);
  const uint16_t cardColor = g_display->color565(248, 250, 252);
  const uint16_t mutedCardColor = g_display->color565(232, 238, 244);
  const uint16_t inkColor = g_display->color565(17, 24, 39);
  const uint16_t mutedInkColor = g_display->color565(71, 85, 105);
  constexpr int16_t kOuterPadding = 20;
  constexpr int16_t kHeaderY = 16;
  constexpr int16_t kHeaderCardHeight = 52;
  constexpr int16_t kMainCardY = 88;
  constexpr int16_t kMainCardHeight = 144;
  constexpr int16_t kDetailCardY = 248;
  constexpr int16_t kDetailCardHeight = 152;

  g_display->fillScreen(pageColor);
  g_display->fillRoundRect(kOuterPadding, kHeaderY, kScreenWidth - (kOuterPadding * 2), kHeaderCardHeight, 16,
                           accentColor);
  g_display->fillRoundRect(kOuterPadding, kMainCardY, kScreenWidth - (kOuterPadding * 2), kMainCardHeight, 22,
                           cardColor);
  g_display->fillRoundRect(kOuterPadding, kDetailCardY, kScreenWidth - (kOuterPadding * 2), kDetailCardHeight, 22,
                           mutedCardColor);

  drawTextBlock(kOuterPadding + 20, kHeaderY, kScreenWidth - ((kOuterPadding + 20) * 2), kHeaderCardHeight, title, 2,
                WHITE, accentColor, true, true, DisplayTextStyle::Title);
  drawTextBlock(kOuterPadding + 28, kMainCardY, kScreenWidth - ((kOuterPadding + 28) * 2), kMainCardHeight, message,
                3, inkColor, cardColor, true, true);
  drawTextBlock(kOuterPadding + 24, kDetailCardY + 16, kScreenWidth - ((kOuterPadding + 24) * 2),
                kDetailCardHeight - 32, detail, 2, mutedInkColor, mutedCardColor, false, true);

  const String footer = String("IP: ") + currentIpText();
  drawFooterLine(footer, accentColor);
  commitDisplayFrame();
}

void drawStandbyScreen() {
  if (!g_displayReady) {
    return;
  }

  g_display->fillScreen(BLACK);
  drawTextBlock(0, 0, kScreenWidth, kScreenHeight, "Standby", 2, WHITE, BLACK, true, true);
  commitDisplayFrame();
}

void drawProvisioningScreen() {
  if (!g_displayReady) {
    return;
  }

  clearSelfTestMode();
  restoreActiveBacklight();

  const uint16_t pageColor = g_display->color565(8, 16, 28);
  const uint16_t inkColor = g_display->color565(245, 247, 250);
  const uint16_t mutedColor = g_display->color565(175, 187, 203);
  const uint16_t accentColor = g_display->color565(243, 156, 18);
  const uint16_t lineColor = g_display->color565(39, 59, 87);
  const String openUrl = baseUrl();
  String renderKey;
  renderKey.reserve(g_apSsid.length() + g_apPassword.length() + openUrl.length() + 16U);
  renderKey += g_apSsid;
  renderKey += '|';
  renderKey += g_apPassword;
  renderKey += '|';
  renderKey += openUrl;
  if (g_runtime.screenMode == ScreenMode::Provisioning && renderKey == g_lastProvisioningRenderKey) {
    return;
  }
  g_lastProvisioningRenderKey = renderKey;

  g_display->fillScreen(pageColor);
  g_display->fillRect(40, 68, 720, 2, lineColor);
  g_display->fillRect(40, 350, 720, 2, lineColor);

  drawTextBlock(40, 28, 720, 24, kProjectName, 2, mutedColor, pageColor, false, false);
  drawTextBlock(40, 96, 720, 24, "Wi-Fi setup mode", 2, inkColor, pageColor, false, false);

  drawTextBlock(56, 164, 140, 24, "SSID:", 2, mutedColor, pageColor, false, false);
  drawTextBlock(190, 164, 550, 24, g_apSsid, 2, accentColor, pageColor, false, false);

  drawTextBlock(56, 220, 140, 24, "Password:", 2, mutedColor, pageColor, false, false);
  drawTextBlock(190, 220, 550, 24, spacedDisplayText(g_apPassword), 2, inkColor, pageColor, false, false);

  drawTextBlock(56, 276, 140, 24, "Open:", 2, mutedColor, pageColor, false, false);
  drawTextBlock(190, 276, 550, 24, openUrl, 2, inkColor, pageColor, false, false);

  drawFooterLine("Connect to the AP, open the address above, then save Wi-Fi settings", g_display->color565(25, 40, 63));
  commitDisplayFrame();
  g_runtime.screenMode = ScreenMode::Provisioning;
}

void drawWaitingScreen() {
  clearSelfTestMode();
  if (g_apConfigMode) {
    drawProvisioningScreen();
    return;
  }
  String detail;
  detail.reserve(448);
  detail += "Mode: ";
  detail += "waiting";
  detail += "\nStatus: ";
  detail += "ready for next frame";
  detail += "\nSSID: ";
  detail += configuredWifiSsidText();
  detail += "\nLink mode: ";
  detail += wifiLinkModeText();
  detail += "\nIP: ";
  detail += currentIpText();
  detail += "\nHost: ";
  detail += g_settings.wifiHostname;
  if (isAdminAuthEnabled()) {
    detail += "\nAdmin password: ";
    detail += activeAdminPassword();
  }
  detail += "\nPanel: 800x480";
  detail += "\nTimeout policy: ";
  detail += timeoutPolicyText();
  detail += "\nStandby policy: ";
  detail += standbyPolicyText();
  detail += "\nWi-Fi power save: ";
  detail += wifiPowerSaveCode(g_settings.wifiPowerSave);
  detail += "\nWi-Fi tx power: ";
  detail += wifiTxPowerText(g_settings.wifiTxPowerQuarterDbm);
  detail += "\nTCP stream: :";
  detail += String(g_settings.tcpStreamPort);
  detail += "\nAuth: ";
  detail += (hasAnyHttpUserKey() || hasAnyTcpUserKey()) ? "enabled" : "disabled";
  drawStatusScreen(kProjectName, "Waiting for image", detail, g_display->color565(10, 108, 194));
  g_runtime.screenMode = ScreenMode::WaitingImage;
}

void drawBootScreen() {
  clearSelfTestMode();
  if (g_apConfigMode) {
    drawProvisioningScreen();
    return;
  }
  String detail;
  detail.reserve(256);
  detail += "Status: ";
  detail += g_runtime.statusMessage;
  detail += "\nSSID: ";
  detail += configuredWifiSsidText();
  detail += "\nLink mode: ";
  detail += wifiLinkModeText();
  detail += "\nIP: ";
  detail += currentIpText();
  detail += "\nHost: ";
  detail += g_settings.wifiHostname;
  if (isAdminAuthEnabled()) {
    detail += "\nAdmin password: ";
    detail += activeAdminPassword();
  }
  drawStatusScreen(kProjectName, "Booting", detail, g_display->color565(43, 63, 94));
  g_runtime.screenMode = ScreenMode::Boot;
}

void drawErrorScreen(const String &message, const String &hint) {
  clearSelfTestMode();
  g_runtime.lastError = message;
  g_runtime.lastHint = hint;
  setStatus(String("Error: ") + message);
  addLog("error", hint.isEmpty() ? message : message + " | " + hint);

  if (g_settings.preserveImageOnError && currentImageExists()) {
    uint16_t imageWidth = 0;
    uint16_t imageHeight = 0;
    String ignoredError;
    String ignoredHint;
    if (renderImageFromPath(nullptr, true, imageWidth, imageHeight, &ignoredError, &ignoredHint)) {
      String footer = String("Error: ") + message;
      if (!hint.isEmpty()) {
        footer += " / ";
        footer += hint;
      }
      drawFooterLine(footer, g_display->color565(176, 34, 34));
      commitDisplayFrame();
      g_runtime.screenMode = ScreenMode::Error;
      return;
    }
  }

  String detail;
  detail.reserve(320);
  detail += "Reason: ";
  detail += message;
  if (!hint.isEmpty()) {
    detail += "\nHint: ";
    detail += hint;
  }
  detail += "\nIP: ";
  detail += currentIpText();
  detail += "\nLast upload: ";
  detail += g_runtime.lastUploadFileName.isEmpty() ? String("none") : g_runtime.lastUploadFileName;
  detail += "\nFormats: JPEG / RGB565LE";
  drawStatusScreen(kProjectName, "Action failed", detail, g_display->color565(176, 34, 34));
  g_runtime.screenMode = ScreenMode::Error;
}

void drawUpdateScreen(const String &message, size_t bytesWritten) {
  clearSelfTestMode();
  String detail;
  detail.reserve(192);
  detail += "Firmware: ";
  detail += g_updateState.fileName.isEmpty() ? String("uploading") : g_updateState.fileName;
  detail += "\nWritten: ";
  detail += formatBytes(bytesWritten);
  detail += "\nIP: ";
  detail += currentIpText();
  detail += "\nDo not power off during update";
  drawStatusScreen(kProjectName, message, detail, g_display->color565(185, 94, 10));
  g_runtime.screenMode = ScreenMode::UpdatingFirmware;
}

String normalizeSelfTestPattern(String pattern) {
  pattern.trim();
  pattern.toLowerCase();
  if (pattern.isEmpty() || pattern == "startup" || pattern == "dashboard" || pattern == "panel") {
    return String("dashboard");
  }
  if (pattern == "colorbars" || pattern == "bars") {
    return String("colorbars");
  }
  if (pattern == "grid" || pattern == "alignment") {
    return String("grid");
  }
  if (pattern == "off" || pattern == "exit" || pattern == "clear") {
    return String("off");
  }
  return String();
}

void clearSelfTestMode() {
  g_runtime.selfTestActive = false;
  g_runtime.selfTestPattern = "";
}

bool drawSelfTestPattern(const String &patternName) {
  if (!g_displayReady) {
    return false;
  }
  restoreActiveBacklight();

  const String pattern = normalizeSelfTestPattern(patternName);
  if (pattern.isEmpty() || pattern == "off") {
    return false;
  }

  clearLastError();
  g_display->fillScreen(g_display->color565(10, 18, 32));
  g_display->fillRect(0, 0, kScreenWidth, kHeaderHeight, g_display->color565(12, 74, 110));
  drawTextBlock(20, 0, kScreenWidth - 40, kHeaderHeight, "ESP32ScreenServer Self-Test", 2, WHITE,
                g_display->color565(12, 74, 110), true, true, DisplayTextStyle::Title);

  if (pattern == "colorbars") {
    const uint16_t colors[] = {
        g_display->color565(239, 68, 68),  g_display->color565(249, 115, 22), g_display->color565(234, 179, 8),
        g_display->color565(34, 197, 94),  g_display->color565(59, 130, 246), g_display->color565(168, 85, 247),
        g_display->color565(244, 114, 182), g_display->color565(255, 255, 255)};
    const int16_t barWidth = kScreenWidth / 8;
    for (int i = 0; i < 8; ++i) {
      g_display->fillRect(i * barWidth, 84, barWidth, 260, colors[i]);
    }
    drawTextBlock(24, 356, 752, 40, "Self-test: color bars", 3, WHITE, g_display->color565(10, 18, 32), false, true);
    drawTextBlock(24, 400, 752, 28, "Use this page to verify backlight, RGB order and contrast.", 2, WHITE,
                  g_display->color565(10, 18, 32), false, true);
  } else if (pattern == "grid") {
    g_display->fillScreen(g_display->color565(240, 244, 248));
    g_display->fillRect(0, 0, kScreenWidth, kHeaderHeight, g_display->color565(33, 63, 96));
    drawTextBlock(20, 0, kScreenWidth - 40, kHeaderHeight, "ESP32ScreenServer Self-Test", 2, WHITE,
                  g_display->color565(33, 63, 96), true, true, DisplayTextStyle::Title);
    const uint16_t gridColor = g_display->color565(190, 200, 212);
    for (int16_t x = 0; x < static_cast<int16_t>(kScreenWidth); x += 40) {
      g_display->drawFastVLine(x, kHeaderHeight + 8, kScreenHeight - kHeaderHeight - kFooterHeight - 24, gridColor);
    }
    for (int16_t y = kHeaderHeight + 8; y < static_cast<int16_t>(kScreenHeight - kFooterHeight - 16); y += 40) {
      g_display->drawFastHLine(0, y, kScreenWidth, gridColor);
    }
    g_display->drawRect(8, kHeaderHeight + 8, kScreenWidth - 16, kScreenHeight - kHeaderHeight - kFooterHeight - 24,
                        g_display->color565(15, 23, 42));
    g_display->drawLine(0, kHeaderHeight + 8, kScreenWidth - 1, kScreenHeight - kFooterHeight - 17,
                        g_display->color565(220, 38, 38));
    g_display->drawLine(kScreenWidth - 1, kHeaderHeight + 8, 0, kScreenHeight - kFooterHeight - 17,
                        g_display->color565(220, 38, 38));
    drawTextBlock(24, 88, 420, 28, "Self-test: alignment grid", 2, g_display->color565(15, 23, 42),
                  g_display->color565(240, 244, 248), false, true);
    drawTextBlock(24, 120, 520, 28, "Check geometry, scaling and blank edge issues.", 2,
                  g_display->color565(71, 85, 105), g_display->color565(240, 244, 248), false, true);
  } else {
    const uint16_t statusColor = g_display->color565(15, 118, 110);
    const uint16_t networkColor = g_display->color565(29, 78, 216);
    const uint16_t displayColor = g_display->color565(180, 83, 9);
    const uint16_t panelColor = g_display->color565(25, 40, 58);
    g_display->fillRoundRect(24, 96, 240, 112, 22, statusColor);
    g_display->fillRoundRect(280, 96, 240, 112, 22, networkColor);
    g_display->fillRoundRect(536, 96, 240, 112, 22, displayColor);
    g_display->fillRoundRect(24, 232, 752, 152, 24, panelColor);
    drawTextBlock(44, 114, 200, 26, "STATUS", 2, WHITE, statusColor, false, true);
    drawTextBlock(44, 144, 200, 42, "LOCAL SELF-TEST", 2, WHITE, statusColor, false, true);
    drawTextBlock(300, 114, 200, 26, "NETWORK", 2, WHITE, networkColor, false, true);
    drawTextBlock(300, 144, 200, 42, currentIpText(), 2, WHITE, networkColor, false, true);
    drawTextBlock(556, 114, 200, 26, "DISPLAY", 2, WHITE, displayColor, false, true);
    drawTextBlock(556, 144, 200, 42, "800 x 480", 2, WHITE, displayColor, false, true);
    drawTextBlock(48, 256, 704, 46, "Self-test: dashboard", 3, WHITE, panelColor, false, true);
    drawTextBlock(48, 314, 704, 42, "If you see this page clearly, the panel and render path are working.", 2,
                  WHITE, panelColor, false, true);
  }

  const String footer = String("IP: ") + currentIpText();
  drawFooterLine(footer, g_display->color565(12, 74, 110));
  commitDisplayFrame();
  g_runtime.selfTestActive = true;
  g_runtime.selfTestPattern = pattern;
  setStatus(String("Self-test active: ") + pattern);
  g_runtime.screenMode = ScreenMode::SelfTest;
  return true;
}

bool jpegOutput(int16_t x, int16_t y, uint16_t width, uint16_t height, uint16_t *bitmap) {
  if (!g_displayReady) {
    return false;
  }
  if (y >= g_display->height() || x >= g_display->width()) {
    return false;
  }
  g_display->draw16bitRGBBitmap(x, y, bitmap, width, height);
  return true;
}

bool inspectJpegMetadata(const uint8_t *jpegBytes, uint32_t jpegSize, uint16_t &imageWidth, uint16_t &imageHeight,
                         uint32_t &fileBytes, String *errorMessage = nullptr, String *hintMessage = nullptr) {
  const ImageValidationResult validation = validateJpegBytes(jpegBytes, jpegSize);
  if (!validation.ok) {
    if (errorMessage != nullptr) {
      *errorMessage = validation.message;
    }
    if (hintMessage != nullptr) {
      *hintMessage = validation.hint;
    }
    return false;
  }

  imageWidth = validation.width;
  imageHeight = validation.height;
  fileBytes = validation.fileBytes;
  return true;
}

void *allocateImageBuffer(size_t size) {
  if (size == 0U) {
    return nullptr;
  }

  void *buffer = psramFound() ? ps_malloc(size) : nullptr;
  if (buffer == nullptr) {
    buffer = malloc(size);
  }
  return buffer;
}

uint16_t readLittleEndian16(const uint8_t *data) {
  return static_cast<uint16_t>(static_cast<uint16_t>(data[0]) | (static_cast<uint16_t>(data[1]) << 8));
}

uint32_t readLittleEndian32(const uint8_t *data) {
  return static_cast<uint32_t>(data[0]) | (static_cast<uint32_t>(data[1]) << 8) |
         (static_cast<uint32_t>(data[2]) << 16) | (static_cast<uint32_t>(data[3]) << 24);
}

void writeLittleEndian16(uint8_t *data, uint16_t value) {
  if (data == nullptr) {
    return;
  }
  data[0] = static_cast<uint8_t>(value & 0xFFU);
  data[1] = static_cast<uint8_t>((value >> 8) & 0xFFU);
}

void writeLittleEndian32(uint8_t *data, uint32_t value) {
  if (data == nullptr) {
    return;
  }
  data[0] = static_cast<uint8_t>(value & 0xFFU);
  data[1] = static_cast<uint8_t>((value >> 8) & 0xFFU);
  data[2] = static_cast<uint8_t>((value >> 16) & 0xFFU);
  data[3] = static_cast<uint8_t>((value >> 24) & 0xFFU);
}

bool decodeRgb565RleToBuffer(const uint8_t *src, size_t srcLen, uint16_t *dst, size_t pixelCount, String *errorMessage,
                             String *hintMessage) {
  if (src == nullptr || dst == nullptr || pixelCount == 0U) {
    if (errorMessage != nullptr) {
      *errorMessage = "rgb565 rle buffer unavailable";
    }
    if (hintMessage != nullptr) {
      *hintMessage = "send a complete frame";
    }
    return false;
  }

  size_t srcOffset = 0;
  size_t outPixels = 0;
  while (outPixels < pixelCount) {
    if ((srcOffset + 4U) > srcLen) {
      if (errorMessage != nullptr) {
        *errorMessage = "rgb565 rle payload truncated";
      }
      if (hintMessage != nullptr) {
        *hintMessage = "each run must contain 2-byte length and 2-byte rgb565 pixel";
      }
      return false;
    }

    const uint16_t runLength = readLittleEndian16(src + srcOffset);
    const uint16_t pixel = readLittleEndian16(src + srcOffset + 2U);
    srcOffset += 4U;
    if (runLength == 0U) {
      if (errorMessage != nullptr) {
        *errorMessage = "rgb565 rle run length cannot be zero";
      }
      if (hintMessage != nullptr) {
        *hintMessage = "encode runs using length >= 1";
      }
      return false;
    }
    if ((outPixels + runLength) > pixelCount) {
      if (errorMessage != nullptr) {
        *errorMessage = "rgb565 rle run exceeds frame size";
      }
      if (hintMessage != nullptr) {
        *hintMessage = "sum of run lengths must equal width*height";
      }
      return false;
    }

    uint16_t *out = dst + outPixels;
    for (uint16_t i = 0; i < runLength; ++i) {
      *(out++) = pixel;
    }
    outPixels += runLength;
  }

  if (srcOffset != srcLen) {
    if (errorMessage != nullptr) {
      *errorMessage = "rgb565 rle payload has trailing bytes";
    }
    if (hintMessage != nullptr) {
      *hintMessage = "frame body must end exactly after the last run";
    }
    return false;
  }
  return true;
}

bool decodeIndex8RleToBuffer(const uint8_t *src, size_t srcLen, uint16_t *dst, size_t pixelCount, uint16_t paletteCount,
                             String *errorMessage, String *hintMessage) {
  if (src == nullptr || dst == nullptr || pixelCount == 0U) {
    if (errorMessage != nullptr) {
      *errorMessage = "index8 rle buffer unavailable";
    }
    if (hintMessage != nullptr) {
      *hintMessage = "send a complete frame";
    }
    return false;
  }
  if (paletteCount == 0U || paletteCount > 256U) {
    if (errorMessage != nullptr) {
      *errorMessage = "invalid palette count";
    }
    if (hintMessage != nullptr) {
      *hintMessage = "palette count must be between 1 and 256";
    }
    return false;
  }

  const size_t paletteBytes = static_cast<size_t>(paletteCount) * 2U;
  if (srcLen < paletteBytes) {
    if (errorMessage != nullptr) {
      *errorMessage = "index8 rle palette truncated";
    }
    if (hintMessage != nullptr) {
      *hintMessage = "body must start with palette_count * 2 rgb565le bytes";
    }
    return false;
  }

  uint16_t palette[256] = {0};
  for (uint16_t i = 0; i < paletteCount; ++i) {
    palette[i] = readLittleEndian16(src + (static_cast<size_t>(i) * 2U));
  }

  size_t srcOffset = paletteBytes;
  size_t outPixels = 0;
  while (outPixels < pixelCount) {
    if ((srcOffset + 3U) > srcLen) {
      if (errorMessage != nullptr) {
        *errorMessage = "index8 rle payload truncated";
      }
      if (hintMessage != nullptr) {
        *hintMessage = "each run must contain 2-byte length and 1-byte palette index";
      }
      return false;
    }

    const uint16_t runLength = readLittleEndian16(src + srcOffset);
    const uint8_t paletteIndex = src[srcOffset + 2U];
    srcOffset += 3U;
    if (runLength == 0U) {
      if (errorMessage != nullptr) {
        *errorMessage = "index8 rle run length cannot be zero";
      }
      if (hintMessage != nullptr) {
        *hintMessage = "encode runs using length >= 1";
      }
      return false;
    }
    if (paletteIndex >= paletteCount) {
      if (errorMessage != nullptr) {
        *errorMessage = "index8 rle palette index out of range";
      }
      if (hintMessage != nullptr) {
        *hintMessage = "palette index must be smaller than Palette-Count";
      }
      return false;
    }
    if ((outPixels + runLength) > pixelCount) {
      if (errorMessage != nullptr) {
        *errorMessage = "index8 rle run exceeds frame size";
      }
      if (hintMessage != nullptr) {
        *hintMessage = "sum of run lengths must equal width*height";
      }
      return false;
    }

    const uint16_t pixel = palette[paletteIndex];
    uint16_t *out = dst + outPixels;
    for (uint16_t i = 0; i < runLength; ++i) {
      *(out++) = pixel;
    }
    outPixels += runLength;
  }

  if (srcOffset != srcLen) {
    if (errorMessage != nullptr) {
      *errorMessage = "index8 rle payload has trailing bytes";
    }
    if (hintMessage != nullptr) {
      *hintMessage = "frame body must end exactly after the last run";
    }
    return false;
  }
  return true;
}

jpg_scale_t jpgScaleFromFactor(uint8_t scaleFactor) {
  switch (scaleFactor) {
    case 8:
      return JPG_SCALE_8X;
    case 4:
      return JPG_SCALE_4X;
    case 2:
      return JPG_SCALE_2X;
    default:
      return JPG_SCALE_NONE;
  }
}

bool renderImageBuffer(const uint8_t *jpegBytes, uint32_t imageBytes, bool clearScreen, uint16_t &imageWidth,
                       uint16_t &imageHeight, String *errorMessage = nullptr, String *hintMessage = nullptr) {
  if (!g_displayReady || jpegBytes == nullptr || imageBytes == 0U) {
    if (errorMessage != nullptr) {
      *errorMessage = "image data not available";
    }
    if (hintMessage != nullptr) {
      *hintMessage = "upload a new image";
    }
    return false;
  }

  if (!inspectJpegMetadata(jpegBytes, imageBytes, imageWidth, imageHeight, imageBytes, errorMessage, hintMessage)) {
    return false;
  }

  return renderImageBufferPrepared(jpegBytes, imageBytes, clearScreen, imageWidth, imageHeight, errorMessage, hintMessage);
}

bool renderImageBufferPrepared(const uint8_t *jpegBytes, uint32_t imageBytes, bool clearScreen, uint16_t imageWidth,
                               uint16_t imageHeight, String *errorMessage = nullptr, String *hintMessage = nullptr) {
  if (!g_displayReady || jpegBytes == nullptr || imageBytes == 0U || imageWidth == 0U || imageHeight == 0U) {
    if (errorMessage != nullptr) {
      *errorMessage = "image data not available";
    }
    if (hintMessage != nullptr) {
      *hintMessage = "upload a new image";
    }
    return false;
  }

  uint8_t scale = 1;
  while (((imageWidth / scale) > kScreenWidth || (imageHeight / scale) > kScreenHeight) && scale < 8) {
    scale *= 2;
  }

  const int16_t drawWidth = static_cast<int16_t>((imageWidth + scale - 1U) / scale);
  const int16_t drawHeight = static_cast<int16_t>((imageHeight + scale - 1U) / scale);
  const int16_t drawX = ((static_cast<int16_t>(kScreenWidth) - drawWidth) > 0)
                            ? (static_cast<int16_t>(kScreenWidth) - drawWidth) / 2
                            : 0;
  const int16_t drawY = ((static_cast<int16_t>(kScreenHeight) - drawHeight) > 0)
                            ? (static_cast<int16_t>(kScreenHeight) - drawHeight) / 2
                            : 0;
  const bool isFullFrameDirectRender =
      (scale == 1U) && (drawWidth == static_cast<int16_t>(kScreenWidth)) &&
      (drawHeight == static_cast<int16_t>(kScreenHeight)) && (drawX == 0) && (drawY == 0);

  if (clearScreen && !isFullFrameDirectRender) {
    g_display->fillScreen(g_settings.backgroundColor);
  }

  const size_t rgb565Bytes = static_cast<size_t>(drawWidth) * static_cast<size_t>(drawHeight) * 2U;
  if (isFullFrameDirectRender) {
    uint16_t *framebuffer = g_display->getFramebuffer();
    if (framebuffer == nullptr) {
      if (errorMessage != nullptr) {
        *errorMessage = "display framebuffer unavailable";
      }
      if (hintMessage != nullptr) {
        *hintMessage = "restart the device and retry";
      }
      return false;
    }

    const bool drawOk = jpg2rgb565(jpegBytes, imageBytes, reinterpret_cast<uint8_t *>(framebuffer), jpgScaleFromFactor(scale));
    if (!drawOk) {
      if (errorMessage != nullptr) {
        *errorMessage = "jpeg decode failed";
      }
      if (hintMessage != nullptr) {
        *hintMessage = "jpeg decoder rejected the file";
      }
      return false;
    }

    g_perf.lastRenderPath = "backbuffer_fullframe_jpeg";
    commitDisplayFrame();
    return true;
  }

  const size_t totalNeeded = static_cast<size_t>(imageBytes) + rgb565Bytes + kDecodeSafetyReserveBytes;
  if (largestAvailableImageBlock() < rgb565Bytes || totalAvailableImageMemory() < totalNeeded) {
    if (errorMessage != nullptr) {
      *errorMessage = "insufficient memory for image decode";
    }
    if (hintMessage != nullptr) {
      *hintMessage = "reduce upload size or image dimensions";
    }
    return false;
  }

  uint8_t *rgb565Buffer = static_cast<uint8_t *>(allocateImageBuffer(rgb565Bytes));
  if (rgb565Buffer == nullptr) {
    if (errorMessage != nullptr) {
      *errorMessage = "insufficient memory for decoded image";
    }
    if (hintMessage != nullptr) {
      *hintMessage = "reduce image size or free memory";
    }
    return false;
  }

  const bool drawOk = jpg2rgb565(jpegBytes, imageBytes, rgb565Buffer, jpgScaleFromFactor(scale));
  if (!drawOk) {
    freeImageMemory(rgb565Buffer);
    if (errorMessage != nullptr) {
      *errorMessage = "jpeg decode failed";
    }
    if (hintMessage != nullptr) {
      *hintMessage = "jpeg decoder rejected the file";
    }
    return false;
  }

  bool renderOk = true;
  g_display->draw16bitRGBBitmap(drawX, drawY, reinterpret_cast<uint16_t *>(rgb565Buffer), drawWidth, drawHeight);
  g_perf.lastRenderPath = "staging_rgb565_copy_jpeg";
  commitDisplayFrame();
  freeImageMemory(rgb565Buffer);
  return renderOk;
}

bool renderRgb565BufferPrepared(const uint8_t *rgb565Bytes, uint32_t imageBytes, bool clearScreen, uint16_t imageWidth,
                                uint16_t imageHeight, String *errorMessage = nullptr, String *hintMessage = nullptr) {
  if (!g_displayReady || rgb565Bytes == nullptr || imageBytes == 0U || imageWidth == 0U || imageHeight == 0U) {
    if (errorMessage != nullptr) {
      *errorMessage = "image data not available";
    }
    if (hintMessage != nullptr) {
      *hintMessage = "push a new frame";
    }
    return false;
  }

  const uint32_t expectedBytes = static_cast<uint32_t>(imageWidth) * static_cast<uint32_t>(imageHeight) * 2U;
  if (imageBytes != expectedBytes) {
    if (errorMessage != nullptr) {
      *errorMessage = "rgb565 frame size mismatch";
    }
    if (hintMessage != nullptr) {
      *hintMessage = "body size must equal width*height*2";
    }
    return false;
  }
  if (imageWidth > kScreenWidth || imageHeight > kScreenHeight) {
    if (errorMessage != nullptr) {
      *errorMessage = "rgb565 dimensions exceed screen size";
    }
    if (hintMessage != nullptr) {
      *hintMessage = "use 800x480 or smaller";
    }
    return false;
  }

  const bool isFullFrameDirectRender =
      (imageWidth == kScreenWidth) && (imageHeight == kScreenHeight);
  if (clearScreen && !isFullFrameDirectRender) {
    g_display->fillScreen(g_settings.backgroundColor);
  }

  if (isFullFrameDirectRender) {
    const bool renderOk = copyFullFrameToDisplay(reinterpret_cast<const uint16_t *>(rgb565Bytes), imageBytes,
                                                 errorMessage, hintMessage);
    g_perf.lastRenderPath = "backbuffer_fullframe_raw";
    return renderOk;
  }

  const int16_t drawX = (kScreenWidth - static_cast<int16_t>(imageWidth)) / 2;
  const int16_t drawY = (kScreenHeight - static_cast<int16_t>(imageHeight)) / 2;
  g_display->draw16bitRGBBitmap(drawX < 0 ? 0 : drawX, drawY < 0 ? 0 : drawY,
                                reinterpret_cast<uint16_t *>(const_cast<uint8_t *>(rgb565Bytes)), imageWidth,
                                imageHeight);
  g_perf.lastRenderPath = "rgb565_bitmap_copy";
  commitDisplayFrame();
  return true;
}

bool renderRgb565RleBufferPrepared(const uint8_t *rleBytes, uint32_t imageBytes, bool clearScreen, uint16_t imageWidth,
                                   uint16_t imageHeight, String *errorMessage = nullptr, String *hintMessage = nullptr) {
  const size_t pixelCount = static_cast<size_t>(imageWidth) * static_cast<size_t>(imageHeight);
  const size_t rgb565Bytes = pixelCount * 2U;
  if (!g_displayReady || rleBytes == nullptr || imageBytes == 0U || imageWidth == 0U || imageHeight == 0U) {
    if (errorMessage != nullptr) {
      *errorMessage = "image data not available";
    }
    if (hintMessage != nullptr) {
      *hintMessage = "push a new frame";
    }
    return false;
  }
  if (imageWidth > kScreenWidth || imageHeight > kScreenHeight) {
    if (errorMessage != nullptr) {
      *errorMessage = "rgb565 rle dimensions exceed screen size";
    }
    if (hintMessage != nullptr) {
      *hintMessage = "use 800x480 or smaller";
    }
    return false;
  }

  const bool isFullFrameDirectRender = (imageWidth == kScreenWidth) && (imageHeight == kScreenHeight);
  if (clearScreen && !isFullFrameDirectRender) {
    g_display->fillScreen(g_settings.backgroundColor);
  }

  if (isFullFrameDirectRender) {
    uint16_t *framebuffer = g_display->getFramebuffer();
    if (framebuffer == nullptr) {
      if (errorMessage != nullptr) {
        *errorMessage = "display framebuffer unavailable";
      }
      if (hintMessage != nullptr) {
        *hintMessage = "restart the device and retry";
      }
      return false;
    }

    const bool decodeOk = decodeRgb565RleToBuffer(rleBytes, imageBytes, framebuffer, pixelCount, errorMessage, hintMessage);
    if (!decodeOk) {
      return false;
    }
    g_perf.lastRenderPath = "backbuffer_fullframe_rle";
    commitDisplayFrame();
    return true;
  }

  uint8_t *rgb565Buffer = static_cast<uint8_t *>(allocateImageBuffer(rgb565Bytes));
  if (rgb565Buffer == nullptr) {
    if (errorMessage != nullptr) {
      *errorMessage = "insufficient memory for decoded image";
    }
    if (hintMessage != nullptr) {
      *hintMessage = "reduce image size or free memory";
    }
    return false;
  }
  const bool decodeOk = decodeRgb565RleToBuffer(rleBytes, imageBytes, reinterpret_cast<uint16_t *>(rgb565Buffer),
                                                pixelCount, errorMessage, hintMessage);
  if (!decodeOk) {
    freeImageMemory(rgb565Buffer);
    return false;
  }
  bool renderOk = true;
  const int16_t drawX = (kScreenWidth - static_cast<int16_t>(imageWidth)) / 2;
  const int16_t drawY = (kScreenHeight - static_cast<int16_t>(imageHeight)) / 2;
  g_display->draw16bitRGBBitmap(drawX < 0 ? 0 : drawX, drawY < 0 ? 0 : drawY,
                                reinterpret_cast<uint16_t *>(rgb565Buffer), imageWidth, imageHeight);
  g_perf.lastRenderPath = "decode_rgb565le_rle_then_copy";
  commitDisplayFrame();
  freeImageMemory(rgb565Buffer);
  return renderOk;
}

bool renderIndex8RleBufferPrepared(const uint8_t *rleBytes, uint32_t imageBytes, bool clearScreen, uint16_t imageWidth,
                                   uint16_t imageHeight, uint16_t paletteCount, String *errorMessage = nullptr,
                                   String *hintMessage = nullptr) {
  const size_t pixelCount = static_cast<size_t>(imageWidth) * static_cast<size_t>(imageHeight);
  const size_t rgb565Bytes = pixelCount * 2U;
  if (!g_displayReady || rleBytes == nullptr || imageBytes == 0U || imageWidth == 0U || imageHeight == 0U) {
    if (errorMessage != nullptr) {
      *errorMessage = "image data not available";
    }
    if (hintMessage != nullptr) {
      *hintMessage = "push a new frame";
    }
    return false;
  }
  if (imageWidth > kScreenWidth || imageHeight > kScreenHeight) {
    if (errorMessage != nullptr) {
      *errorMessage = "index8 rle dimensions exceed screen size";
    }
    if (hintMessage != nullptr) {
      *hintMessage = "use 800x480 or smaller";
    }
    return false;
  }

  const bool isFullFrameDirectRender = (imageWidth == kScreenWidth) && (imageHeight == kScreenHeight);
  if (clearScreen && !isFullFrameDirectRender) {
    g_display->fillScreen(g_settings.backgroundColor);
  }

  if (isFullFrameDirectRender) {
    uint16_t *framebuffer = g_display->getFramebuffer();
    if (framebuffer == nullptr) {
      if (errorMessage != nullptr) {
        *errorMessage = "display framebuffer unavailable";
      }
      if (hintMessage != nullptr) {
        *hintMessage = "restart the device and retry";
      }
      return false;
    }

    const bool decodeOk =
        decodeIndex8RleToBuffer(rleBytes, imageBytes, framebuffer, pixelCount, paletteCount, errorMessage, hintMessage);
    if (!decodeOk) {
      return false;
    }
    g_perf.lastRenderPath = "backbuffer_fullframe_index8";
    commitDisplayFrame();
    return true;
  }

  uint8_t *rgb565Buffer = static_cast<uint8_t *>(allocateImageBuffer(rgb565Bytes));
  if (rgb565Buffer == nullptr) {
    if (errorMessage != nullptr) {
      *errorMessage = "insufficient memory for decoded image";
    }
    if (hintMessage != nullptr) {
      *hintMessage = "reduce image size or free memory";
    }
    return false;
  }
  const bool decodeOk = decodeIndex8RleToBuffer(rleBytes, imageBytes, reinterpret_cast<uint16_t *>(rgb565Buffer),
                                                pixelCount, paletteCount, errorMessage, hintMessage);
  if (!decodeOk) {
    freeImageMemory(rgb565Buffer);
    return false;
  }
  bool renderOk = true;
  const int16_t drawX = (kScreenWidth - static_cast<int16_t>(imageWidth)) / 2;
  const int16_t drawY = (kScreenHeight - static_cast<int16_t>(imageHeight)) / 2;
  g_display->draw16bitRGBBitmap(drawX < 0 ? 0 : drawX, drawY < 0 ? 0 : drawY,
                                reinterpret_cast<uint16_t *>(rgb565Buffer), imageWidth, imageHeight);
  g_perf.lastRenderPath = "decode_index8_rle_then_copy";
  commitDisplayFrame();
  freeImageMemory(rgb565Buffer);
  return renderOk;
}

bool renderImageFromPath(const char *path, bool clearScreen, uint16_t &imageWidth, uint16_t &imageHeight,
                         String *errorMessage = nullptr, String *hintMessage = nullptr) {
  (void)path;
  imageWidth = g_currentImage.width;
  imageHeight = g_currentImage.height;
  if (g_currentImage.format == ImageFormat::Rgb565Le) {
    return renderRgb565BufferPrepared(g_currentImage.jpegBytes, g_currentImage.jpegSize, clearScreen, imageWidth,
                                      imageHeight, errorMessage, hintMessage);
  }
  if (g_currentImage.format == ImageFormat::Rgb565LeRle) {
    return renderRgb565RleBufferPrepared(g_currentImage.jpegBytes, g_currentImage.jpegSize, clearScreen, imageWidth,
                                         imageHeight, errorMessage, hintMessage);
  }
  if (g_currentImage.format == ImageFormat::Index8Rle) {
    return renderIndex8RleBufferPrepared(g_currentImage.jpegBytes, g_currentImage.jpegSize, clearScreen, imageWidth,
                                         imageHeight, g_currentImage.paletteCount, errorMessage, hintMessage);
  }
  return renderImageBuffer(g_currentImage.jpegBytes, g_currentImage.jpegSize, clearScreen, imageWidth, imageHeight,
                           errorMessage, hintMessage);
}

UploadProcessResult processIncomingImageBuffer(uint8_t *&jpegBytes, uint32_t jpegSize, const String &fileName,
                                               const String &sourceTag) {
  UploadProcessResult result;
  result.bytes = jpegSize;
  const unsigned long frameStartedAtMs = millis();

  if (jpegBytes == nullptr || jpegSize == 0U) {
    result.code = 400;
    result.message = "empty upload";
    result.hint = "frame did not contain image bytes";
    result.stage = "receiving";
    addHistory("rejected", normalizeUploadFileName(fileName), 0, 0, 0, String(sourceTag) + " empty image body");
    drawErrorScreen("empty upload", "send a complete JPEG frame");
    clearUploadBreadcrumb();
    return result;
  }

  clearSelfTestMode();

  uint16_t imageWidth = 0;
  uint16_t imageHeight = 0;
  uint32_t imageBytes = 0;
  String errorMessage;
  String hintMessage;

  markUploadBreadcrumb(UploadBreadcrumbStage::Validating, fileName, jpegSize, String(sourceTag) + " validating JPEG");
  const unsigned long validateStartedAtMs = millis();
  if (!inspectJpegMetadata(jpegBytes, jpegSize, imageWidth, imageHeight, imageBytes, &errorMessage, &hintMessage)) {
    result.validateMs = millis() - validateStartedAtMs;
    result.totalMs = millis() - frameStartedAtMs;
    result.code = 422;
    result.message = errorMessage.isEmpty() ? String("invalid jpeg") : String("invalid jpeg: ") + errorMessage;
    result.hint = hintMessage;
    result.stage = "validate";
    addHistory("rejected", normalizeUploadFileName(fileName), jpegSize, 0, 0,
               errorMessage.isEmpty() ? String(sourceTag) + " invalid jpeg" : String(sourceTag) + " " + errorMessage);
    drawErrorScreen(errorMessage.isEmpty() ? String("invalid JPEG") : errorMessage,
                    hintMessage.isEmpty() ? String("use baseline JPEG, not progressive or other formats")
                                          : hintMessage);
    clearUploadBreadcrumb();
    return result;
  }
  result.validateMs = millis() - validateStartedAtMs;

  markUploadBreadcrumb(UploadBreadcrumbStage::Decoding, fileName, jpegSize, String(sourceTag) + " decoding JPEG");
  const unsigned long renderStartedAtMs = millis();
  if (!renderImageBufferPrepared(jpegBytes, jpegSize, g_settings.clearBeforeDraw, imageWidth, imageHeight, &errorMessage,
                                 &hintMessage)) {
    result.renderMs = millis() - renderStartedAtMs;
    result.totalMs = millis() - frameStartedAtMs;
    result.code = 422;
    result.message =
        errorMessage.isEmpty() ? String("jpeg decode failed") : String("jpeg decode failed: ") + errorMessage;
    result.hint = hintMessage;
    result.stage = "decode";
    result.width = imageWidth;
    result.height = imageHeight;
    addHistory("rejected", normalizeUploadFileName(fileName), jpegSize, imageWidth, imageHeight,
               errorMessage.isEmpty() ? String(sourceTag) + " jpeg decode failed" : String(sourceTag) + " " + errorMessage);
    drawErrorScreen(errorMessage.isEmpty() ? String("jpeg decode failed") : errorMessage,
                    hintMessage.isEmpty() ? String("reduce image size or re-export baseline JPEG") : hintMessage);
    clearUploadBreadcrumb();
    return result;
  }
  result.renderMs = millis() - renderStartedAtMs;

  markUploadBreadcrumb(UploadBreadcrumbStage::Activating, fileName, jpegSize, String(sourceTag) + " activating image");
  uint8_t *completedImage = jpegBytes;
  jpegBytes = nullptr;
  adoptCurrentImageMemory(completedImage, jpegSize, imageWidth, imageHeight, ImageFormat::Jpeg,
                          normalizeUploadFileName(fileName));
  g_runtime.lastImageAtMs = millis();
  g_runtime.standbyReferenceAtMs = g_runtime.lastImageAtMs;
  g_runtime.lastUploadFileName = normalizeUploadFileName(fileName);
  g_runtime.timeoutActive = false;
  logStandbyClearedByFreshFrame(sourceTag);
  g_runtime.standbyActive = false;
  g_runtime.imageRestoredAtBoot = false;
  updateCurrentImageMetadata();
  clearLastError();
  clearUploadBreadcrumb();
  restoreActiveBacklight();
  result.totalMs = millis() - frameStartedAtMs;
  setStatus(F("Image uploaded and rendered"));
  addLog("info", String(sourceTag) + " image uploaded: " + g_runtime.lastUploadFileName + " " +
                     String(g_runtime.lastImageWidth) + "x" + String(g_runtime.lastImageHeight) + " " +
                     formatBytes(g_runtime.lastImageBytes) + " total=" + String(result.totalMs) + "ms validate=" +
                     String(result.validateMs) + "ms render=" + String(result.renderMs) + "ms");
  addHistory("ok", g_runtime.lastUploadFileName, g_runtime.lastImageBytes, g_runtime.lastImageWidth,
             g_runtime.lastImageHeight, String(sourceTag) + " image uploaded and rendered");
  g_runtime.screenMode = ScreenMode::ShowingImage;

  result.code = 200;
  result.message = "image uploaded and rendered";
  result.stage = "complete";
  result.width = imageWidth;
  result.height = imageHeight;
  result.bytes = jpegSize;
  recordFramePerformance(sourceTag, jpegSize, imageWidth, imageHeight, result.validateMs, result.renderMs, result.totalMs);
  return result;
}

UploadProcessResult processIncomingRgb565Buffer(uint8_t *&frameBytes, uint32_t frameSize, uint16_t imageWidth,
                                                uint16_t imageHeight, const String &fileName, const String &sourceTag) {
  UploadProcessResult result;
  result.bytes = frameSize;
  result.width = imageWidth;
  result.height = imageHeight;
  const unsigned long frameStartedAtMs = millis();

  if (frameBytes == nullptr || frameSize == 0U) {
    result.code = 400;
    result.message = "empty upload";
    result.hint = "frame did not contain rgb565 bytes";
    result.stage = "receiving";
    addHistory("rejected", normalizeUploadFileName(fileName), 0, 0, 0, String(sourceTag) + " empty rgb565 body");
    drawErrorScreen("empty upload", "send a complete RGB565 frame");
    clearUploadBreadcrumb();
    return result;
  }

  clearSelfTestMode();

  const unsigned long validateStartedAtMs = millis();
  const uint32_t expectedBytes = static_cast<uint32_t>(imageWidth) * static_cast<uint32_t>(imageHeight) * 2U;
  String errorMessage;
  String hintMessage;
  if (imageWidth == 0U || imageHeight == 0U) {
    errorMessage = "rgb565 dimensions missing";
    hintMessage = "send Image-Width and Image-Height headers";
  } else if (imageWidth > g_settings.maxImageWidth || imageHeight > g_settings.maxImageHeight) {
    errorMessage = "rgb565 dimensions exceed configured limit";
    hintMessage = String("limit is ") + String(g_settings.maxImageWidth) + "x" + String(g_settings.maxImageHeight);
  } else if ((static_cast<uint32_t>(imageWidth) * static_cast<uint32_t>(imageHeight)) > g_settings.maxImagePixels) {
    errorMessage = "rgb565 pixel count exceeds configured limit";
    hintMessage = String("limit is ") + String(g_settings.maxImagePixels) + " pixels";
  } else if (frameSize != expectedBytes) {
    errorMessage = "rgb565 frame size mismatch";
    hintMessage = "body size must equal width*height*2";
  }
  result.validateMs = millis() - validateStartedAtMs;

  if (!errorMessage.isEmpty()) {
    result.code = 422;
    result.message = errorMessage;
    result.hint = hintMessage;
    result.stage = "validate";
    result.totalMs = millis() - frameStartedAtMs;
    addHistory("rejected", normalizeUploadFileName(fileName), frameSize, imageWidth, imageHeight,
               String(sourceTag) + " " + errorMessage);
    drawErrorScreen(errorMessage, hintMessage);
    clearUploadBreadcrumb();
    return result;
  }

  markUploadBreadcrumb(UploadBreadcrumbStage::Decoding, fileName, frameSize, String(sourceTag) + " copying RGB565");
  const unsigned long renderStartedAtMs = millis();
  if (!renderRgb565BufferPrepared(frameBytes, frameSize, g_settings.clearBeforeDraw, imageWidth, imageHeight,
                                  &errorMessage, &hintMessage)) {
    result.renderMs = millis() - renderStartedAtMs;
    result.totalMs = millis() - frameStartedAtMs;
    result.code = 422;
    result.message = errorMessage.isEmpty() ? String("rgb565 render failed") : errorMessage;
    result.hint = hintMessage;
    result.stage = "decode";
    addHistory("rejected", normalizeUploadFileName(fileName), frameSize, imageWidth, imageHeight,
               String(sourceTag) + " rgb565 render failed");
    drawErrorScreen(result.message, hintMessage.isEmpty() ? String("verify raw frame bytes and dimensions") : hintMessage);
    clearUploadBreadcrumb();
    return result;
  }
  result.renderMs = millis() - renderStartedAtMs;

  markUploadBreadcrumb(UploadBreadcrumbStage::Activating, fileName, frameSize, String(sourceTag) + " activating rgb565");
  uint8_t *completedImage = frameBytes;
  frameBytes = nullptr;
  adoptCurrentImageMemory(completedImage, frameSize, imageWidth, imageHeight, ImageFormat::Rgb565Le,
                          normalizeUploadFileName(fileName));
  g_runtime.lastImageAtMs = millis();
  g_runtime.standbyReferenceAtMs = g_runtime.lastImageAtMs;
  g_runtime.lastUploadFileName = normalizeUploadFileName(fileName);
  g_runtime.timeoutActive = false;
  logStandbyClearedByFreshFrame(sourceTag);
  g_runtime.standbyActive = false;
  g_runtime.imageRestoredAtBoot = false;
  updateCurrentImageMetadata();
  clearLastError();
  clearUploadBreadcrumb();
  restoreActiveBacklight();
  result.totalMs = millis() - frameStartedAtMs;
  setStatus(F("RGB565 frame rendered"));
  addLog("info", String(sourceTag) + " rgb565 frame rendered: " + g_runtime.lastUploadFileName + " " +
                     String(g_runtime.lastImageWidth) + "x" + String(g_runtime.lastImageHeight) + " " +
                     formatBytes(g_runtime.lastImageBytes) + " total=" + String(result.totalMs) + "ms validate=" +
                     String(result.validateMs) + "ms render=" + String(result.renderMs) + "ms");
  addHistory("ok", g_runtime.lastUploadFileName, g_runtime.lastImageBytes, g_runtime.lastImageWidth,
             g_runtime.lastImageHeight, String(sourceTag) + " rgb565 frame rendered");
  g_runtime.screenMode = ScreenMode::ShowingImage;

  result.code = 200;
  result.message = "rgb565 frame rendered";
  result.stage = "complete";
  recordFramePerformance(sourceTag, frameSize, imageWidth, imageHeight, result.validateMs, result.renderMs, result.totalMs);
  return result;
}

UploadProcessResult processIncomingRgb565RleBuffer(uint8_t *&frameBytes, uint32_t frameSize, uint16_t imageWidth,
                                                   uint16_t imageHeight, const String &fileName,
                                                   const String &sourceTag) {
  UploadProcessResult result;
  result.bytes = frameSize;
  result.width = imageWidth;
  result.height = imageHeight;
  const unsigned long frameStartedAtMs = millis();

  if (frameBytes == nullptr || frameSize == 0U) {
    result.code = 400;
    result.message = "empty upload";
    result.hint = "frame did not contain rgb565 rle bytes";
    result.stage = "receiving";
    addHistory("rejected", normalizeUploadFileName(fileName), 0, 0, 0, String(sourceTag) + " empty rgb565 rle body");
    drawErrorScreen("empty upload", "send a complete RGB565 RLE frame");
    clearUploadBreadcrumb();
    return result;
  }

  clearSelfTestMode();

  const unsigned long validateStartedAtMs = millis();
  String errorMessage;
  String hintMessage;
  if (imageWidth == 0U || imageHeight == 0U) {
    errorMessage = "rgb565 rle dimensions missing";
    hintMessage = "send Image-Width and Image-Height headers";
  } else if (imageWidth > g_settings.maxImageWidth || imageHeight > g_settings.maxImageHeight) {
    errorMessage = "rgb565 rle dimensions exceed configured limit";
    hintMessage = String("limit is ") + String(g_settings.maxImageWidth) + "x" + String(g_settings.maxImageHeight);
  } else if ((static_cast<uint32_t>(imageWidth) * static_cast<uint32_t>(imageHeight)) > g_settings.maxImagePixels) {
    errorMessage = "rgb565 rle pixel count exceeds configured limit";
    hintMessage = String("limit is ") + String(g_settings.maxImagePixels) + " pixels";
  }
  result.validateMs = millis() - validateStartedAtMs;

  if (!errorMessage.isEmpty()) {
    result.code = 422;
    result.message = errorMessage;
    result.hint = hintMessage;
    result.stage = "validate";
    result.totalMs = millis() - frameStartedAtMs;
    addHistory("rejected", normalizeUploadFileName(fileName), frameSize, imageWidth, imageHeight,
               String(sourceTag) + " " + errorMessage);
    drawErrorScreen(errorMessage, hintMessage);
    clearUploadBreadcrumb();
    return result;
  }

  markUploadBreadcrumb(UploadBreadcrumbStage::Decoding, fileName, frameSize, String(sourceTag) + " decoding RGB565 RLE");
  const unsigned long renderStartedAtMs = millis();
  if (!renderRgb565RleBufferPrepared(frameBytes, frameSize, g_settings.clearBeforeDraw, imageWidth, imageHeight,
                                     &errorMessage, &hintMessage)) {
    result.renderMs = millis() - renderStartedAtMs;
    result.totalMs = millis() - frameStartedAtMs;
    result.code = 422;
    result.message = errorMessage.isEmpty() ? String("rgb565 rle render failed") : errorMessage;
    result.hint = hintMessage;
    result.stage = "decode";
    addHistory("rejected", normalizeUploadFileName(fileName), frameSize, imageWidth, imageHeight,
               String(sourceTag) + " rgb565 rle render failed");
    drawErrorScreen(result.message, hintMessage.isEmpty() ? String("verify runs and frame dimensions") : hintMessage);
    clearUploadBreadcrumb();
    return result;
  }
  result.renderMs = millis() - renderStartedAtMs;

  markUploadBreadcrumb(UploadBreadcrumbStage::Activating, fileName, frameSize, String(sourceTag) + " activating rgb565 rle");
  uint8_t *completedImage = frameBytes;
  frameBytes = nullptr;
  adoptCurrentImageMemory(completedImage, frameSize, imageWidth, imageHeight, ImageFormat::Rgb565LeRle,
                          normalizeUploadFileName(fileName));
  g_runtime.lastImageAtMs = millis();
  g_runtime.standbyReferenceAtMs = g_runtime.lastImageAtMs;
  g_runtime.lastUploadFileName = normalizeUploadFileName(fileName);
  g_runtime.timeoutActive = false;
  logStandbyClearedByFreshFrame(sourceTag);
  g_runtime.standbyActive = false;
  g_runtime.imageRestoredAtBoot = false;
  updateCurrentImageMetadata();
  clearLastError();
  clearUploadBreadcrumb();
  restoreActiveBacklight();
  result.totalMs = millis() - frameStartedAtMs;
  setStatus(F("RGB565 RLE frame rendered"));
  addLog("info", String(sourceTag) + " rgb565 rle frame rendered: " + g_runtime.lastUploadFileName + " " +
                     String(g_runtime.lastImageWidth) + "x" + String(g_runtime.lastImageHeight) + " " +
                     formatBytes(g_runtime.lastImageBytes) + " total=" + String(result.totalMs) + "ms validate=" +
                     String(result.validateMs) + "ms render=" + String(result.renderMs) + "ms");
  addHistory("ok", g_runtime.lastUploadFileName, g_runtime.lastImageBytes, g_runtime.lastImageWidth,
             g_runtime.lastImageHeight, String(sourceTag) + " rgb565 rle frame rendered");
  g_runtime.screenMode = ScreenMode::ShowingImage;

  result.code = 200;
  result.message = "rgb565 rle frame rendered";
  result.stage = "complete";
  recordFramePerformance(sourceTag, frameSize, imageWidth, imageHeight, result.validateMs, result.renderMs, result.totalMs);
  return result;
}

UploadProcessResult processIncomingIndex8RleBuffer(uint8_t *&frameBytes, uint32_t frameSize, uint16_t imageWidth,
                                                   uint16_t imageHeight, uint16_t paletteCount, const String &fileName,
                                                   const String &sourceTag) {
  UploadProcessResult result;
  result.bytes = frameSize;
  result.width = imageWidth;
  result.height = imageHeight;
  const unsigned long frameStartedAtMs = millis();

  if (frameBytes == nullptr || frameSize == 0U) {
    result.code = 400;
    result.message = "empty upload";
    result.hint = "frame did not contain index8 rle bytes";
    result.stage = "receiving";
    addHistory("rejected", normalizeUploadFileName(fileName), 0, 0, 0, String(sourceTag) + " empty index8 rle body");
    drawErrorScreen("empty upload", "send a complete INDEX8 RLE frame");
    clearUploadBreadcrumb();
    return result;
  }

  clearSelfTestMode();

  const unsigned long validateStartedAtMs = millis();
  String errorMessage;
  String hintMessage;
  if (imageWidth == 0U || imageHeight == 0U) {
    errorMessage = "index8 rle dimensions missing";
    hintMessage = "send Image-Width and Image-Height headers";
  } else if (paletteCount == 0U || paletteCount > 256U) {
    errorMessage = "index8 rle palette count missing";
    hintMessage = "send Palette-Count between 1 and 256";
  } else if (imageWidth > g_settings.maxImageWidth || imageHeight > g_settings.maxImageHeight) {
    errorMessage = "index8 rle dimensions exceed configured limit";
    hintMessage = String("limit is ") + String(g_settings.maxImageWidth) + "x" + String(g_settings.maxImageHeight);
  } else if ((static_cast<uint32_t>(imageWidth) * static_cast<uint32_t>(imageHeight)) > g_settings.maxImagePixels) {
    errorMessage = "index8 rle pixel count exceeds configured limit";
    hintMessage = String("limit is ") + String(g_settings.maxImagePixels) + " pixels";
  }
  result.validateMs = millis() - validateStartedAtMs;

  if (!errorMessage.isEmpty()) {
    result.code = 422;
    result.message = errorMessage;
    result.hint = hintMessage;
    result.stage = "validate";
    result.totalMs = millis() - frameStartedAtMs;
    addHistory("rejected", normalizeUploadFileName(fileName), frameSize, imageWidth, imageHeight,
               String(sourceTag) + " " + errorMessage);
    drawErrorScreen(errorMessage, hintMessage);
    clearUploadBreadcrumb();
    return result;
  }

  markUploadBreadcrumb(UploadBreadcrumbStage::Decoding, fileName, frameSize, String(sourceTag) + " decoding INDEX8 RLE");
  const unsigned long renderStartedAtMs = millis();
  if (!renderIndex8RleBufferPrepared(frameBytes, frameSize, g_settings.clearBeforeDraw, imageWidth, imageHeight,
                                     paletteCount, &errorMessage, &hintMessage)) {
    result.renderMs = millis() - renderStartedAtMs;
    result.totalMs = millis() - frameStartedAtMs;
    result.code = 422;
    result.message = errorMessage.isEmpty() ? String("index8 rle render failed") : errorMessage;
    result.hint = hintMessage;
    result.stage = "decode";
    addHistory("rejected", normalizeUploadFileName(fileName), frameSize, imageWidth, imageHeight,
               String(sourceTag) + " index8 rle render failed");
    drawErrorScreen(result.message, hintMessage.isEmpty() ? String("verify palette and runs") : hintMessage);
    clearUploadBreadcrumb();
    return result;
  }
  result.renderMs = millis() - renderStartedAtMs;

  markUploadBreadcrumb(UploadBreadcrumbStage::Activating, fileName, frameSize, String(sourceTag) + " activating index8 rle");
  uint8_t *completedImage = frameBytes;
  frameBytes = nullptr;
  adoptCurrentImageMemory(completedImage, frameSize, imageWidth, imageHeight, ImageFormat::Index8Rle,
                          normalizeUploadFileName(fileName), paletteCount);
  g_runtime.lastImageAtMs = millis();
  g_runtime.standbyReferenceAtMs = g_runtime.lastImageAtMs;
  g_runtime.lastUploadFileName = normalizeUploadFileName(fileName);
  g_runtime.timeoutActive = false;
  logStandbyClearedByFreshFrame(sourceTag);
  g_runtime.standbyActive = false;
  g_runtime.imageRestoredAtBoot = false;
  updateCurrentImageMetadata();
  clearLastError();
  clearUploadBreadcrumb();
  restoreActiveBacklight();
  result.totalMs = millis() - frameStartedAtMs;
  setStatus(F("INDEX8 RLE frame rendered"));
  addLog("info", String(sourceTag) + " index8 rle frame rendered: " + g_runtime.lastUploadFileName + " " +
                     String(g_runtime.lastImageWidth) + "x" + String(g_runtime.lastImageHeight) + " " +
                     formatBytes(g_runtime.lastImageBytes) + " total=" + String(result.totalMs) + "ms validate=" +
                     String(result.validateMs) + "ms render=" + String(result.renderMs) + "ms");
  addHistory("ok", g_runtime.lastUploadFileName, g_runtime.lastImageBytes, g_runtime.lastImageWidth,
             g_runtime.lastImageHeight, String(sourceTag) + " index8 rle frame rendered");
  g_runtime.screenMode = ScreenMode::ShowingImage;

  result.code = 200;
  result.message = "index8 rle frame rendered";
  result.stage = "complete";
  recordFramePerformance(sourceTag, frameSize, imageWidth, imageHeight, result.validateMs, result.renderMs, result.totalMs);
  return result;
}

bool isImageTimedOut() {
  if (!currentImageExists() || g_settings.imageTimeoutSec == 0U || g_runtime.lastImageAtMs == 0) {
    return false;
  }
  const unsigned long timeoutMs = g_settings.imageTimeoutSec * 1000UL;
  return (millis() - g_runtime.lastImageAtMs) >= timeoutMs;
}

bool isImageStandbyDue() {
  if (g_apConfigMode || !hasWifiCredentials()) {
    return false;
  }
  if (g_settings.standbyTimeoutSec == 0U) {
    return false;
  }
  const unsigned long referenceMs =
      g_runtime.lastImageAtMs != 0U ? g_runtime.lastImageAtMs : g_runtime.standbyReferenceAtMs;
  if (referenceMs == 0U) {
    return false;
  }
  const unsigned long standbyMs = g_settings.standbyTimeoutSec * 1000UL;
  return (millis() - referenceMs) >= standbyMs;
}

void clearLastError() {
  g_runtime.lastError = "";
  g_runtime.lastHint = "";
}

void updateCurrentImageMetadata() {
  if (!currentImageExists()) {
    g_runtime.lastImageBytes = 0;
    g_runtime.lastImageWidth = 0;
    g_runtime.lastImageHeight = 0;
    return;
  }

  g_runtime.lastImageBytes = g_currentImage.jpegSize;
  g_runtime.lastImageWidth = g_currentImage.width;
  g_runtime.lastImageHeight = g_currentImage.height;
}

void refreshDisplayState(bool force = false) {
  if (!g_displayReady) {
    return;
  }

  if (g_updateState.active) {
    drawUpdateScreen("Updating firmware", g_updateState.bytesWritten);
    return;
  }

  if (g_runtime.selfTestActive) {
    if (force) {
      drawSelfTestPattern(g_runtime.selfTestPattern);
    }
    return;
  }

  if (g_apConfigMode) {
    g_runtime.timeoutActive = false;
    g_runtime.standbyActive = false;
    restoreActiveBacklight();
    setStatus(String("AP config mode: ") + g_apSsid);
    if (!force && g_runtime.screenMode == ScreenMode::Provisioning) {
      return;
    }
    drawProvisioningScreen();
    return;
  }

  const bool imagePresent = currentImageExists();
  const bool timedOut = isImageTimedOut();
  const bool standbyDue = isImageStandbyDue();
  const bool needTimedRefresh = timedOut && ((millis() - g_runtime.lastTimedScreenRefreshMs) >= kTimedOutRefreshMs);
  const bool standbyWasActive = g_runtime.standbyActive;

  if (!force && g_runtime.timeoutActive == timedOut && g_runtime.standbyActive == standbyDue && !needTimedRefresh) {
    if (imagePresent && !timedOut && !standbyDue && g_runtime.screenMode == ScreenMode::ShowingImage) {
      return;
    }
    if (imagePresent && standbyDue && g_runtime.screenMode == ScreenMode::Standby) {
      return;
    }
    if (!imagePresent && g_runtime.screenMode == ScreenMode::WaitingImage) {
      return;
    }
  }

  if (!standbyDue && standbyWasActive) {
    String message = "standby cleared";
    if (!imagePresent) {
      message += " / image unavailable";
    } else {
      message += " / active rendering resumed";
    }
    addLog("info", message);
  }
  if (standbyDue && !standbyWasActive) {
    addLog("info", String("standby entered: timeout=") + String(g_settings.standbyTimeoutSec) +
                       "s action=" + standbyActionCode(g_settings.standbyAction));
  }

  g_runtime.timeoutActive = timedOut;
  g_runtime.standbyActive = standbyDue;

  if (standbyDue) {
    setStatus(String("Standby after ") + formatDurationSeconds(g_settings.standbyTimeoutSec));
    applyStandbyBacklight();
    drawStandbyScreen();
    g_runtime.screenMode = ScreenMode::Standby;
    return;
  }

  if (!imagePresent) {
    restoreActiveBacklight();
    setStatus(F("Waiting for image upload"));
    drawWaitingScreen();
    return;
  }

  if (timedOut && !g_settings.keepImageOnTimeout) {
    restoreActiveBacklight();
    setStatus(String("Image timeout after ") + formatDurationSeconds(g_settings.imageTimeoutSec));
    String detail;
    detail.reserve(384);
    detail += "Mode: timeout";
    detail += "\nStatus: waiting for next frame";
    detail += "\nNo fresh image for ";
    detail += uploadAgeText();
    detail += "\nConfigured timeout: ";
    detail += formatDurationSeconds(g_settings.imageTimeoutSec);
    detail += "\nLast image: ";
    detail += g_runtime.lastUploadFileName.isEmpty() ? String("saved image") : g_runtime.lastUploadFileName;
    detail += "\nIP: ";
    detail += currentIpText();
    detail += "\nTCP stream: :";
    detail += String(g_settings.tcpStreamPort);
    detail += "\nWi-Fi: ";
    detail += WiFi.isConnected() ? "connected" : "disconnected";
    detail += "\nSend a new frame to recover";
    drawStatusScreen(kProjectName, "Waiting for image", detail, g_display->color565(176, 34, 34));
    g_runtime.screenMode = ScreenMode::TimedOut;
    g_runtime.lastTimedScreenRefreshMs = millis();
    return;
  }

  restoreActiveBacklight();

  uint16_t imageWidth = 0;
  uint16_t imageHeight = 0;
  String errorMessage;
  String hintMessage;
  if (!renderImageFromPath(nullptr, g_settings.clearBeforeDraw || timedOut || force, imageWidth, imageHeight,
                           &errorMessage, &hintMessage)) {
    drawErrorScreen(errorMessage.isEmpty() ? String("failed to render saved image") : errorMessage,
                    hintMessage.isEmpty() ? String("re-upload a baseline JPEG") : hintMessage);
    return;
  }

  g_runtime.lastImageWidth = imageWidth;
  g_runtime.lastImageHeight = imageHeight;

  if (timedOut) {
    setStatus(String("Image timeout after ") + formatDurationSeconds(g_settings.imageTimeoutSec));
    if (g_settings.keepImageOnTimeout) {
      g_runtime.screenMode = ScreenMode::TimedOut;
      g_runtime.lastTimedScreenRefreshMs = millis();
      return;
    }
    g_runtime.screenMode = ScreenMode::TimedOut;
    g_runtime.lastTimedScreenRefreshMs = millis();
    return;
  }

  clearLastError();
  setStatus(F("Image rendered"));
  g_runtime.screenMode = ScreenMode::ShowingImage;
}

void loadSettings() {
  g_settings = AppSettings();
  for (size_t i = 0; i < kMaxUsers; ++i) {
    g_users[i] = UserAccount();
  }
  if (!g_storageReady || !LittleFS.exists(kConfigPath)) {
    return;
  }

  File file = LittleFS.open(kConfigPath, FILE_READ);
  if (!file) {
    addLog("warn", "failed to open config file");
    return;
  }

  while (file.available()) {
    String line = file.readStringUntil('\n');
    line.trim();
    if (line.isEmpty()) {
      continue;
    }
    const int separator = line.indexOf('=');
    if (separator <= 0) {
      continue;
    }
    const String key = line.substring(0, separator);
    const String value = decodePersistedValue(line.substring(separator + 1));
    if (key == "maxUploadBytes") g_settings.maxUploadBytes = static_cast<uint32_t>(value.toInt());
    else if (key == "backgroundColor") g_settings.backgroundColor = hexToColor565(value);
    else if (key == "clearBeforeDraw") g_settings.clearBeforeDraw = parseBoolArgValue(value);
    else if (key == "wifiPowerSave") g_settings.wifiPowerSave = parseWifiPowerSave(value);
    else if (key == "wifiTxPowerQuarterDbm") g_settings.wifiTxPowerQuarterDbm = normalizeWifiTxPowerQuarterDbm(value.toInt());
    else if (key == "wifiAutoReconnect") g_settings.wifiAutoReconnect = parseBoolArgValue(value);
    else if (key == "imageTimeoutSec") g_settings.imageTimeoutSec = static_cast<uint32_t>(value.toInt());
    else if (key == "keepImageOnTimeout") g_settings.keepImageOnTimeout = parseBoolArgValue(value);
    else if (key == "standbyTimeoutSec") g_settings.standbyTimeoutSec = static_cast<uint32_t>(value.toInt());
    else if (key == "standbyAction") g_settings.standbyAction = parseStandbyAction(value);
    else if (key == "maxImageWidth") g_settings.maxImageWidth = static_cast<uint16_t>(value.toInt());
    else if (key == "maxImageHeight") g_settings.maxImageHeight = static_cast<uint16_t>(value.toInt());
    else if (key == "maxImagePixels") g_settings.maxImagePixels = static_cast<uint32_t>(value.toInt());
    else if (key == "requireJpegMime") g_settings.requireJpegMime = parseBoolArgValue(value);
    else if (key == "requireJpegExtension") g_settings.requireJpegExtension = parseBoolArgValue(value);
    else if (key == "preserveImageOnError") g_settings.preserveImageOnError = parseBoolArgValue(value);
    else if (key == "tcpStreamPort") g_settings.tcpStreamPort = static_cast<uint16_t>(value.toInt());
    else if (key == "tcpIdleTimeoutSec") g_settings.tcpIdleTimeoutSec = static_cast<uint16_t>(value.toInt());
    else if (key == "tcpDiscardLowerPriorityFrames") g_settings.tcpDiscardLowerPriorityFrames = parseBoolArgValue(value);
    else if (key.startsWith("user")) {
      int dot = key.indexOf('.');
      if (dot > 4) {
        const int index = key.substring(4, dot).toInt();
        if (index >= 0 && index < static_cast<int>(kMaxUsers)) {
          const String field = key.substring(dot + 1);
          if (field == "enabled") g_users[index].enabled = parseBoolArgValue(value);
          else if (field == "name") g_users[index].name = value;
          else if (field == "httpKey") g_users[index].httpKey = value;
          else if (field == "tcpKey") g_users[index].tcpKey = value;
          else if (field == "priority") g_users[index].priority = static_cast<uint8_t>(value.toInt());
        }
      }
    }
  }

  if (g_settings.tcpStreamPort == 0U) {
    g_settings.tcpStreamPort = kDefaultTcpStreamPort;
  }
  if (g_settings.tcpIdleTimeoutSec == 0U) {
    g_settings.tcpIdleTimeoutSec = kDefaultTcpIdleTimeoutSec;
  }

  file.close();
  addLog("info", "settings loaded from LittleFS");
}

void saveSettings() {
  if (!g_storageReady) {
    addLog("warn", "settings not saved because LittleFS is unavailable");
    return;
  }

  LittleFS.remove(kConfigPath);
  File file = LittleFS.open(kConfigPath, FILE_WRITE);
  if (!file) {
    addLog("error", "failed to open config file for writing");
    return;
  }

  file.print(String("maxUploadBytes=") + String(g_settings.maxUploadBytes) + "\n");
  file.print(String("backgroundColor=") + color565ToHex(g_settings.backgroundColor) + "\n");
  file.print(String("clearBeforeDraw=") + (g_settings.clearBeforeDraw ? "1" : "0") + "\n");
  file.print(String("wifiPowerSave=") + (g_settings.wifiPowerSave ? "1" : "0") + "\n");
  file.print(String("wifiTxPowerQuarterDbm=") + String(g_settings.wifiTxPowerQuarterDbm) + "\n");
  file.print(String("wifiAutoReconnect=") + (g_settings.wifiAutoReconnect ? "1" : "0") + "\n");
  file.print(String("imageTimeoutSec=") + String(g_settings.imageTimeoutSec) + "\n");
  file.print(String("keepImageOnTimeout=") + (g_settings.keepImageOnTimeout ? "1" : "0") + "\n");
  file.print(String("standbyTimeoutSec=") + String(g_settings.standbyTimeoutSec) + "\n");
  file.print(String("standbyAction=") + standbyActionCode(g_settings.standbyAction) + "\n");
  file.print(String("maxImageWidth=") + String(g_settings.maxImageWidth) + "\n");
  file.print(String("maxImageHeight=") + String(g_settings.maxImageHeight) + "\n");
  file.print(String("maxImagePixels=") + String(g_settings.maxImagePixels) + "\n");
  file.print(String("requireJpegMime=") + (g_settings.requireJpegMime ? "1" : "0") + "\n");
  file.print(String("requireJpegExtension=") + (g_settings.requireJpegExtension ? "1" : "0") + "\n");
  file.print(String("preserveImageOnError=") + (g_settings.preserveImageOnError ? "1" : "0") + "\n");
  file.print(String("tcpStreamPort=") + String(g_settings.tcpStreamPort) + "\n");
  file.print(String("tcpIdleTimeoutSec=") + String(g_settings.tcpIdleTimeoutSec) + "\n");
  file.print(String("tcpDiscardLowerPriorityFrames=") + (g_settings.tcpDiscardLowerPriorityFrames ? "1" : "0") + "\n");
  for (size_t i = 0; i < kMaxUsers; ++i) {
    file.print(String("user") + String(i) + ".enabled=" + (g_users[i].enabled ? "1" : "0") + "\n");
    file.print(String("user") + String(i) + ".name=" + encodePersistedValue(g_users[i].name) + "\n");
    file.print(String("user") + String(i) + ".httpKey=" + encodePersistedValue(g_users[i].httpKey) + "\n");
    file.print(String("user") + String(i) + ".tcpKey=" + encodePersistedValue(g_users[i].tcpKey) + "\n");
    file.print(String("user") + String(i) + ".priority=" + String(g_users[i].priority) + "\n");
  }
  file.close();
  addLog("info", "settings saved to LittleFS");
}

void loadSecuritySettings() {
  if (!g_storageReady || !LittleFS.exists(kSecurityPath)) {
    return;
  }

  File file = LittleFS.open(kSecurityPath, FILE_READ);
  if (!file) {
    addLog("warn", "failed to open security file");
    return;
  }

  while (file.available()) {
    String line = file.readStringUntil('\n');
    line.trim();
    if (line.isEmpty()) {
      continue;
    }
    const int separator = line.indexOf('=');
    if (separator <= 0) {
      continue;
    }
    const String key = line.substring(0, separator);
    const String value = decodePersistedValue(line.substring(separator + 1));
    if (key == "wifiSsid") g_settings.wifiSsid = value;
    else if (key == "wifiPassword") g_settings.wifiPassword = value;
    else if (key == "wifiHostname") g_settings.wifiHostname = normalizedWifiHostname(value);
    else if (key == "adminPassword") g_settings.adminPassword = value;
  }

  file.close();
  addLog("info", "security settings loaded from LittleFS");
}

void saveSecuritySettings() {
  if (!g_storageReady) {
    addLog("warn", "security settings not saved because LittleFS is unavailable");
    return;
  }

  LittleFS.remove(kSecurityPath);
  File file = LittleFS.open(kSecurityPath, FILE_WRITE);
  if (!file) {
    addLog("error", "failed to open security file for writing");
    return;
  }

  file.print(String("wifiSsid=") + encodePersistedValue(g_settings.wifiSsid) + "\n");
  file.print(String("wifiPassword=") + encodePersistedValue(g_settings.wifiPassword) + "\n");
  file.print(String("wifiHostname=") + encodePersistedValue(g_settings.wifiHostname) + "\n");
  file.print(String("adminPassword=") + encodePersistedValue(g_settings.adminPassword) + "\n");
  file.close();
  addLog("info", "security settings saved to LittleFS");
}

bool parseBoolArgValue(const String &value) {
  return value == "1" || value == "true" || value == "on" || value == "yes";
}

bool isTcpClientOnline(TcpClientState &clientState) {
  return clientState.connected && clientState.client && clientState.client.connected();
}

int findPrimaryTcpClientIndex() {
  int bestIndex = -1;
  int bestPriority = -1;
  unsigned long bestActivity = 0;
  for (size_t i = 0; i < kMaxTcpClients; ++i) {
    if (!isTcpClientOnline(g_tcpClients[i])) {
      continue;
    }
    if (static_cast<int>(g_tcpClients[i].userPriority) > bestPriority ||
        (static_cast<int>(g_tcpClients[i].userPriority) == bestPriority &&
         g_tcpClients[i].lastActivityAtMs >= bestActivity)) {
      bestPriority = g_tcpClients[i].userPriority;
      bestActivity = g_tcpClients[i].lastActivityAtMs;
      bestIndex = static_cast<int>(i);
    }
  }
  return bestIndex;
}

size_t tcpOnlineClientCount() {
  size_t count = 0;
  for (size_t i = 0; i < kMaxTcpClients; ++i) {
    if (isTcpClientOnline(g_tcpClients[i])) {
      count += 1U;
    }
  }
  return count;
}

void resetUploadState(int code = 500, const String &message = "idle") {
  freeImageMemory(g_uploadState.buffer);
  g_uploadState = FileUploadState();
  g_uploadState.responseCode = code;
  g_uploadState.responseMessage = message;
}

void setUploadResponse(int code, const String &message, const String &hint, const String &stage) {
  g_uploadState.responseCode = code;
  g_uploadState.responseMessage = message;
  g_uploadState.responseHint = hint;
  g_uploadState.responseStage = stage;
}

void resetFirmwareUpdateState(int code = 500, const String &message = "idle") {
  g_updateState = FirmwareUpdateState();
  g_updateState.responseCode = code;
  g_updateState.responseMessage = message;
}

String buildStatusJson() {
  String json;
  json.reserve(1792);
  const int primaryTcpIndex = findPrimaryTcpClientIndex();
  const bool primaryTcpOnline = primaryTcpIndex >= 0;
  json += F("{\"ssid\":\"");
  json += escapeJson(g_apConfigMode ? g_apSsid : (WiFi.isConnected() ? WiFi.SSID() : configuredWifiSsidText()));
  json += F("\",\"projectName\":\"");
  json += escapeJson(String(kProjectName));
  json += F("\",\"hostname\":\"");
  json += escapeJson(g_settings.wifiHostname);
  json += F("\",\"ip\":\"");
  json += escapeJson(currentIpText());
  json += F("\",\"wifiConnected\":");
  json += WiFi.isConnected() ? "true" : "false";
  json += F(",\"wifiConfigured\":");
  json += hasWifiCredentials() ? "true" : "false";
  json += F(",\"wifiMode\":\"");
  json += escapeJson(wifiLinkModeText());
  json += F("\",\"wifiApActive\":");
  json += g_apConfigMode ? "true" : "false";
  json += F(",\"wifiApSsid\":\"");
  json += escapeJson(g_apConfigMode ? g_apSsid : "");
  json += F("\",\"wifiApIp\":\"");
  json += escapeJson(g_apConfigMode ? WiFi.softAPIP().toString() : "");
  json += F("\",\"wifiApReason\":\"");
  json += escapeJson(g_apConfigMode ? g_apConfigReason : "");
  json += F("\",\"wifiApPassword\":\"");
  json += escapeJson(g_apConfigMode ? g_apPassword : "");
  json += F("\",\"adminPasswordConfigured\":");
  json += g_settings.adminPassword.isEmpty() ? "false" : "true";
  json += F(",\"adminPasswordActive\":\"");
  json += escapeJson(visibleAdminPassword());
  json += F("\",\"wifiPowerSave\":\"");
  json += escapeJson(wifiPowerSaveCode(g_settings.wifiPowerSave));
  json += F("\",\"wifiTxPowerQuarterDbm\":");
  json += String(g_settings.wifiTxPowerQuarterDbm);
  json += F(",\"wifiTxPowerText\":\"");
  json += escapeJson(wifiTxPowerText(g_settings.wifiTxPowerQuarterDbm));
  json += F("\",\"wifiAutoReconnect\":");
  json += g_settings.wifiAutoReconnect ? "true" : "false";
  json += F(",\"status\":\"");
  json += escapeJson(g_runtime.statusMessage);
  json += F("\",\"screenMode\":\"");
  json += screenModeLabel(g_runtime.screenMode);
  json += F("\",\"imagePresent\":");
  json += currentImageExists() ? "true" : "false";
  json += F(",\"imageTimedOut\":");
  json += isImageTimedOut() ? "true" : "false";
  json += F(",\"imagePreviewAvailable\":");
  json += currentImagePreviewAvailable() ? "true" : "false";
  json += F(",\"lastError\":\"");
  json += escapeJson(g_runtime.lastError);
  json += F("\",\"lastHint\":\"");
  json += escapeJson(g_runtime.lastHint);
  json += F("\",\"lastUploadFileName\":\"");
  json += escapeJson(g_runtime.lastUploadFileName);
  json += F("\",\"lastUploadAgeSec\":");
  json += String(g_runtime.lastImageAtMs == 0 ? 0UL : (millis() - g_runtime.lastImageAtMs) / 1000UL);
  json += F(",\"imageWidth\":");
  json += String(g_runtime.lastImageWidth);
  json += F(",\"imageHeight\":");
  json += String(g_runtime.lastImageHeight);
  json += F(",\"imageBytes\":");
  json += String(g_runtime.lastImageBytes);
  json += F(",\"imageFormat\":\"");
  json += escapeJson(String(imageFormatLabel(g_currentImage.format)));
  json += F("\"");
  json += F(",\"selfTestActive\":");
  json += g_runtime.selfTestActive ? "true" : "false";
  json += F(",\"selfTestPattern\":\"");
  json += escapeJson(g_runtime.selfTestPattern);
  json += F("\"");
  json += F(",\"authEnabled\":");
  json += (hasAnyHttpUserKey() || hasAnyTcpUserKey()) ? "true" : "false";
  json += F(",\"adminAuthRequired\":");
  json += isAdminAuthEnabled() ? "true" : "false";
  json += F(",\"maxUploadBytes\":");
  json += String(g_settings.maxUploadBytes);
  json += F(",\"maxImageWidth\":");
  json += String(g_settings.maxImageWidth);
  json += F(",\"maxImageHeight\":");
  json += String(g_settings.maxImageHeight);
  json += F(",\"maxImagePixels\":");
  json += String(g_settings.maxImagePixels);
  json += F(",\"clearBeforeDraw\":");
  json += g_settings.clearBeforeDraw ? "true" : "false";
  json += F(",\"imageTimeoutSec\":");
  json += String(g_settings.imageTimeoutSec);
  json += F(",\"keepImageOnTimeout\":");
  json += g_settings.keepImageOnTimeout ? "true" : "false";
  json += F(",\"standbyTimeoutSec\":");
  json += String(g_settings.standbyTimeoutSec);
  json += F(",\"standbyAction\":\"");
  json += escapeJson(standbyActionCode(g_settings.standbyAction));
  json += F("\"");
  json += F(",\"standbyActive\":");
  json += g_runtime.standbyActive ? "true" : "false";
  json += F(",\"backlightPercent\":");
  json += String(g_backlightPercent);
  json += F(",\"backlightDimSupported\":");
  json += g_backlightPwmReady ? "true" : "false";
  json += F(",\"requireJpegMime\":");
  json += g_settings.requireJpegMime ? "true" : "false";
  json += F(",\"requireJpegExtension\":");
  json += g_settings.requireJpegExtension ? "true" : "false";
  json += F(",\"preserveImageOnError\":");
  json += g_settings.preserveImageOnError ? "true" : "false";
  json += F(",\"logCount\":");
  json += String(g_logCount);
  json += F(",\"historyCount\":");
  json += String(g_historyCount);
  json += F(",\"tcpStreamPort\":");
  json += String(g_settings.tcpStreamPort);
  json += F(",\"tcpIdleTimeoutSec\":");
  json += String(g_settings.tcpIdleTimeoutSec);
  json += F(",\"tcpLowerPriorityMode\":\"");
  json += escapeJson(tcpLowerPriorityModeLabel());
  json += F("\"");
  json += F(",\"tcpOnlineClients\":");
  json += String(tcpOnlineClientCount());
  json += F(",\"tcpClientConnected\":");
  json += primaryTcpOnline ? "true" : "false";
  json += F(",\"tcpClientIp\":\"");
  json += escapeJson(primaryTcpOnline ? g_tcpClients[primaryTcpIndex].clientIp : String(""));
  json += F("\",\"tcpFrames\":");
  json += String(primaryTcpOnline ? g_tcpClients[primaryTcpIndex].completedFrames : 0U);
  json += F(",\"tcpLastFrameAgeSec\":");
  json += String((!primaryTcpOnline || g_tcpClients[primaryTcpIndex].lastFrameAtMs == 0)
                     ? 0UL
                     : (millis() - g_tcpClients[primaryTcpIndex].lastFrameAtMs) / 1000UL);
  json += F(",\"tcpPendingBytes\":");
  json += String(primaryTcpOnline ? g_tcpClients[primaryTcpIndex].bytesReceived : 0U);
  json += F(",\"tcpClientPriority\":");
  json += String(primaryTcpOnline ? g_tcpClients[primaryTcpIndex].userPriority : 0U);
  json += F(",\"tcpActiveSessionId\":");
  json += String(primaryTcpOnline ? g_tcpClients[primaryTcpIndex].sessionId : 0U);
  json += F(",\"tcpClientUser\":\"");
  json += escapeJson((primaryTcpOnline && g_tcpClients[primaryTcpIndex].userIndex >= 0)
                         ? g_users[g_tcpClients[primaryTcpIndex].userIndex].name
                         : String(""));
  json += F("\"");
  json += F(",\"tcpProtocol\":\"");
  json += escapeJson(String(kTcpProtocolVersion));
  json += F("\",\"tcpRequestHeaderBytes\":");
  json += String(kTcpRequestHeaderSize);
  json += F(",\"tcpResponseHeaderBytes\":");
  json += String(kTcpResponseHeaderSize);
  json += F(",\"usersPath\":\"/api/users\",\"tcpSessionsDisconnectPath\":\"/api/tcp-sessions/disconnect\"");
  json += F(",\"perfValidateLastMs\":");
  json += String(g_perf.validate.lastMs);
  json += F(",\"perfValidateAvgMs\":");
  json += String(averageTimingStatMs(g_perf.validate));
  json += F(",\"perfValidateMaxMs\":");
  json += String(g_perf.validate.maxMs);
  json += F(",\"perfRenderLastMs\":");
  json += String(g_perf.render.lastMs);
  json += F(",\"perfRenderAvgMs\":");
  json += String(averageTimingStatMs(g_perf.render));
  json += F(",\"perfRenderMaxMs\":");
  json += String(g_perf.render.maxMs);
  json += F(",\"perfFrameLastMs\":");
  json += String(g_perf.frame.lastMs);
  json += F(",\"perfFrameAvgMs\":");
  json += String(averageTimingStatMs(g_perf.frame));
  json += F(",\"perfFrameMaxMs\":");
  json += String(g_perf.frame.maxMs);
  json += F(",\"perfRepaintLastMs\":");
  json += String(g_perf.repaint.lastMs);
  json += F(",\"perfRepaintAvgMs\":");
  json += String(averageTimingStatMs(g_perf.repaint));
  json += F(",\"perfRepaintMaxMs\":");
  json += String(g_perf.repaint.maxMs);
  json += F(",\"perfFrameCount\":");
  json += String(g_perf.frame.count);
  json += F(",\"perfLastFrameBytes\":");
  json += String(g_perf.lastFrameBytes);
  json += F(",\"perfLastFrameWidth\":");
  json += String(g_perf.lastFrameWidth);
  json += F(",\"perfLastFrameHeight\":");
  json += String(g_perf.lastFrameHeight);
  json += F(",\"perfLastBytesPerSec\":");
  json += String(g_perf.lastBytesPerSec);
  json += F(",\"perfLastSource\":\"");
  json += escapeJson(g_perf.lastSource);
  json += F("\",\"perfLastRenderPath\":\"");
  json += escapeJson(g_perf.lastRenderPath);
  json += F("\",\"perfLastAgeMs\":");
  json += String(g_perf.lastCompletedAtMs == 0 ? 0UL : (millis() - g_perf.lastCompletedAtMs));
  json += F(",\"lcdPixelClockHz\":");
  json += String(kPanelPixelClockHz);
  json += F(",\"lcdRefreshHzX100\":");
  json += String(panelRefreshHzX100());
  json += F(",\"nowMs\":");
  json += String(millis());
  json += F(",\"imageUrl\":\"/api/image\",\"historyPath\":\"/api/history\",\"uploadPath\":\"/api/upload\",\"tcpUploadHost\":\"");
  json += escapeJson(currentIpText());
  json += F("\",\"tcpUploadPath\":\"persistent tcp render stream\",\"configPath\":\"/api/config\",\"securityPath\":\"/api/security\",\"clearPath\":\"/api/clear\",\"repaintPath\":\"/api/repaint\",\"updatePath\":\"/api/update\",\"rebootPath\":\"/api/reboot\",\"adminPath\":\"/admin\",\"uptimeSec\":");
  json += String(millis() / 1000UL);
  json += F("}");
  return json;
}

String buildConfigJson() {
  String json;
  json.reserve(512);
  json += F("{\"maxUploadBytes\":");
  json += String(g_settings.maxUploadBytes);
  json += F(",\"projectName\":\"");
  json += escapeJson(String(kProjectName));
  json += F("\"");
  json += F(",\"maxImageWidth\":");
  json += String(g_settings.maxImageWidth);
  json += F(",\"maxImageHeight\":");
  json += String(g_settings.maxImageHeight);
  json += F(",\"maxImagePixels\":");
  json += String(g_settings.maxImagePixels);
  json += F(",\"backgroundColor\":\"");
  json += color565ToHex(g_settings.backgroundColor);
  json += F("\",\"clearBeforeDraw\":");
  json += g_settings.clearBeforeDraw ? "true" : "false";
  json += F(",\"wifiPowerSave\":\"");
  json += escapeJson(wifiPowerSaveCode(g_settings.wifiPowerSave));
  json += F("\",\"wifiTxPowerQuarterDbm\":");
  json += String(g_settings.wifiTxPowerQuarterDbm);
  json += F(",\"wifiTxPowerText\":\"");
  json += escapeJson(wifiTxPowerText(g_settings.wifiTxPowerQuarterDbm));
  json += F("\",\"wifiAutoReconnect\":");
  json += g_settings.wifiAutoReconnect ? "true" : "false";
  json += F(",\"imageTimeoutSec\":");
  json += String(g_settings.imageTimeoutSec);
  json += F(",\"keepImageOnTimeout\":");
  json += g_settings.keepImageOnTimeout ? "true" : "false";
  json += F(",\"standbyTimeoutSec\":");
  json += String(g_settings.standbyTimeoutSec);
  json += F(",\"standbyAction\":\"");
  json += escapeJson(standbyActionCode(g_settings.standbyAction));
  json += F("\"");
  json += F(",\"backlightDimSupported\":");
  json += g_backlightPwmReady ? "true" : "false";
  json += F(",\"backlightSwitchSupported\":true");
  json += F(",\"requireJpegMime\":");
  json += g_settings.requireJpegMime ? "true" : "false";
  json += F(",\"requireJpegExtension\":");
  json += g_settings.requireJpegExtension ? "true" : "false";
  json += F(",\"preserveImageOnError\":");
  json += g_settings.preserveImageOnError ? "true" : "false";
  json += F(",\"tcpStreamPort\":");
  json += String(g_settings.tcpStreamPort);
  json += F(",\"tcpIdleTimeoutSec\":");
  json += String(g_settings.tcpIdleTimeoutSec);
  json += F(",\"tcpProtocol\":\"");
  json += escapeJson(String(kTcpProtocolVersion));
  json += F("\",\"tcpRequestHeaderBytes\":");
  json += String(kTcpRequestHeaderSize);
  json += F(",\"tcpResponseHeaderBytes\":");
  json += String(kTcpResponseHeaderSize);
  json += F(",\"tcpLowerPriorityMode\":\"");
  json += escapeJson(tcpLowerPriorityModeLabel());
  json += F("\"");
  json += F(",\"authEnabled\":");
  json += (hasAnyHttpUserKey() || hasAnyTcpUserKey()) ? "true" : "false";
  json += F(",\"adminAuthRequired\":");
  json += isAdminAuthEnabled() ? "true" : "false";
  json += F(",\"httpAuthEnabled\":");
  json += hasAnyHttpUserKey() ? "true" : "false";
  json += F(",\"tcpAuthEnabled\":");
  json += hasAnyTcpUserKey() ? "true" : "false";
  json += F("}");
  return json;
}

String buildSecurityJson() {
  String json;
  json.reserve(384);
  json += F("{\"projectName\":\"");
  json += escapeJson(String(kProjectName));
  json += F("\",\"wifiSsid\":\"");
  json += escapeJson(g_settings.wifiSsid);
  json += F("\",\"wifiPassword\":\"");
  json += escapeJson(g_settings.wifiPassword);
  json += F("\",\"wifiHostname\":\"");
  json += escapeJson(g_settings.wifiHostname);
  json += F("\",\"adminPassword\":\"");
  json += escapeJson(g_settings.adminPassword);
  json += F("\",\"adminPasswordConfigured\":");
  json += g_settings.adminPassword.isEmpty() ? "false" : "true";
  json += F(",\"adminAuthRequired\":");
  json += isAdminAuthEnabled() ? "true" : "false";
  json += F(",\"wifiConfigured\":");
  json += hasWifiCredentials() ? "true" : "false";
  json += F(",\"wifiConnected\":");
  json += WiFi.isConnected() ? "true" : "false";
  json += F("}");
  return json;
}

String buildUsersJson() {
  String json;
  json.reserve(4096);
  json += F("{\"maxUsers\":");
  json += String(kMaxUsers);
  json += F(",\"maxTcpClients\":");
  json += String(kMaxTcpClients);
  json += F(",\"tcpLowerPriorityMode\":\"");
  json += escapeJson(tcpLowerPriorityModeLabel());
  json += F("\",\"users\":[");

  for (size_t i = 0; i < kMaxUsers; ++i) {
    if (i > 0U) {
      json += ',';
    }
    const size_t onlineCount = userOnlineSessionCount(static_cast<int>(i));
    json += F("{\"index\":");
    json += String(i);
    json += F(",\"enabled\":");
    json += g_users[i].enabled ? "true" : "false";
    json += F(",\"name\":\"");
    json += escapeJson(g_users[i].name);
    json += F("\",\"displayName\":\"");
    json += escapeJson(userDisplayName(static_cast<int>(i)));
    json += F("\",\"httpKey\":\"");
    json += escapeJson(g_users[i].httpKey);
    json += F("\",\"tcpKey\":\"");
    json += escapeJson(g_users[i].tcpKey);
    json += F("\",\"priority\":");
    json += String(g_users[i].priority);
    json += F(",\"online\":");
    json += onlineCount > 0U ? "true" : "false";
    json += F(",\"active\":");
    json += isUserActive(static_cast<int>(i)) ? "true" : "false";
    json += F(",\"sessionCount\":");
    json += String(onlineCount);
    json += F(",\"lastSeenAgeSec\":");
    json += String(g_userRuntime[i].lastSeenAtMs == 0 ? 0UL : (millis() - g_userRuntime[i].lastSeenAtMs) / 1000UL);
    json += F(",\"lastProtocol\":\"");
    json += escapeJson(g_userRuntime[i].lastProtocol);
    json += F("\",\"lastIp\":\"");
    json += escapeJson(g_userRuntime[i].lastIp);
    json += F("\"}");
  }

  json += F("],\"sessions\":[");
  bool firstSession = true;
  const int primaryIndex = findPrimaryTcpClientIndex();
  for (size_t i = 0; i < kMaxTcpClients; ++i) {
    if (!isTcpClientOnline(g_tcpClients[i])) {
      continue;
    }
    if (!firstSession) {
      json += ',';
    }
    firstSession = false;
    json += F("{\"slot\":");
    json += String(i);
    json += F(",\"sessionId\":");
    json += String(g_tcpClients[i].sessionId);
    json += F(",\"userIndex\":");
    json += String(g_tcpClients[i].userIndex);
    json += F(",\"userName\":\"");
    json += escapeJson(g_tcpClients[i].userIndex >= 0 ? userDisplayName(g_tcpClients[i].userIndex) : String("anonymous"));
    json += F("\",\"priority\":");
    json += String(g_tcpClients[i].userPriority);
    json += F(",\"active\":");
    json += (static_cast<int>(i) == primaryIndex) ? "true" : "false";
    json += F(",\"ip\":\"");
    json += escapeJson(g_tcpClients[i].clientIp);
    json += F("\",\"stage\":\"");
    json += escapeJson(String(tcpReadStageLabel(g_tcpClients[i].stage)));
    json += F("\",\"pendingBytes\":");
    json += String(g_tcpClients[i].bytesReceived);
    json += F(",\"payloadBytes\":");
    json += String(g_tcpClients[i].request.contentLength);
    json += F(",\"completedFrames\":");
    json += String(g_tcpClients[i].completedFrames);
    json += F(",\"discardedFrames\":");
    json += String(g_tcpClients[i].discardedFrames);
    json += F(",\"connectedAgeSec\":");
    json += String(g_tcpClients[i].clientConnectedAtMs == 0 ? 0UL : (millis() - g_tcpClients[i].clientConnectedAtMs) / 1000UL);
    json += F(",\"lastActivityAgeSec\":");
    json += String(g_tcpClients[i].lastActivityAtMs == 0 ? 0UL : (millis() - g_tcpClients[i].lastActivityAtMs) / 1000UL);
    json += F(",\"lastFrameAgeSec\":");
    json += String(g_tcpClients[i].lastFrameAtMs == 0 ? 0UL : (millis() - g_tcpClients[i].lastFrameAtMs) / 1000UL);
    json += F(",\"sinkPayloadOnly\":");
    json += g_tcpClients[i].sinkPayloadOnly ? "true" : "false";
    json += F(",\"canRender\":");
    json += canTcpClientRender(g_tcpClients[i]) ? "true" : "false";
    json += F("}");
  }
  json += F("]}");
  return json;
}

void sendJsonMessage(int code, bool ok, const String &message) {
  String body;
  body.reserve(192);
  body += F("{\"ok\":");
  body += ok ? "true" : "false";
  body += F(",\"message\":\"");
  body += escapeJson(message);
  body += F("\"}");
  g_server.send(code, "application/json", body);
}

const EmbeddedWebAsset *findEmbeddedWebAsset(const String &path) {
  for (size_t i = 0; i < kEmbeddedWebAssetCount; ++i) {
    if (path == kEmbeddedWebAssets[i].path) {
      return &kEmbeddedWebAssets[i];
    }
  }
  return nullptr;
}

bool trySendEmbeddedWebAsset(const String &path) {
  String assetPath = path;
  if (assetPath == "/" || assetPath == "/admin") {
    assetPath = "/index.html";
  }

  const EmbeddedWebAsset *asset = findEmbeddedWebAsset(assetPath);
  if (asset == nullptr) {
    return false;
  }

  g_server.sendHeader("Cache-Control", assetPath == "/index.html" ? "no-store" : "public, max-age=3600");
  g_server.send_P(200, asset->contentType, reinterpret_cast<PGM_P>(asset->data), asset->size);
  return true;
}

void handleRoot() {
  if (!trySendEmbeddedWebAsset(g_server.uri())) {
    g_server.send(500, "text/plain; charset=utf-8", "embedded admin asset missing");
  }
}

void handleAdminAuthGet() {
  const bool authenticated = isOperationAuthorized();
  g_server.sendHeader("Cache-Control", "no-store");
  g_server.send(200, "application/json",
                buildAdminAuthJson(authenticated, authenticated ? "ready" : "admin login required"));
}

void handleAdminAuthPost() {
  const bool authenticated = isOperationAuthorized();
  g_server.sendHeader("Cache-Control", "no-store");
  if (!authenticated) {
    g_server.send(401, "application/json", buildAdminAuthJson(false, "invalid admin password"));
    return;
  }
  g_server.send(200, "application/json", buildAdminAuthJson(true, "admin authenticated"));
}

void handleStatusApi() {
  if (!isOperationAuthorized()) {
    sendAdminUnauthorized();
    return;
  }
  g_server.sendHeader("Cache-Control", "no-store");
  g_server.send(200, "application/json", buildStatusJson());
}

void handleCurrentImageGet() {
  if (!currentImageExists()) {
    sendJsonMessage(404, false, "no current image");
    return;
  }
  if (!currentImagePreviewAvailable()) {
    g_server.send(415, "text/plain; charset=utf-8", "current image is not previewable; last frame format is rgb565le");
    return;
  }

  g_server.sendHeader("Cache-Control", "no-store");
  g_server.sendHeader("Content-Disposition", "inline; filename=current.jpg");
  g_server.setContentLength(g_currentImage.jpegSize);
  g_server.send(200, "image/jpeg", "");

  WiFiClient client = g_server.client();
  size_t offset = 0;
  while (offset < g_currentImage.jpegSize) {
    const size_t chunk = (g_currentImage.jpegSize - offset) > 1024U ? 1024U : (g_currentImage.jpegSize - offset);
    client.write(g_currentImage.jpegBytes + offset, chunk);
    offset += chunk;
  }
}

void handleConfigGet() {
  if (!isOperationAuthorized()) {
    sendAdminUnauthorized();
    return;
  }
  g_server.sendHeader("Cache-Control", "no-store");
  g_server.send(200, "application/json", buildConfigJson());
}

void handleSecurityGet() {
  if (!isOperationAuthorized()) {
    sendAdminUnauthorized();
    return;
  }
  g_server.sendHeader("Cache-Control", "no-store");
  g_server.send(200, "application/json", buildSecurityJson());
}

void handleLogsGet() {
  if (!isOperationAuthorized()) {
    sendAdminUnauthorized();
    return;
  }
  g_server.sendHeader("Cache-Control", "no-store");
  size_t limit = kLogCapacity;
  if (g_server.hasArg("limit")) {
    const int requested = g_server.arg("limit").toInt();
    if (requested > 0) {
      limit = static_cast<size_t>(requested);
    }
  }
  g_server.send(200, "application/json", buildLogsJson(limit));
}

void handleHistoryGet() {
  if (!isOperationAuthorized()) {
    sendAdminUnauthorized();
    return;
  }
  g_server.sendHeader("Cache-Control", "no-store");
  size_t limit = kHistoryCapacity;
  if (g_server.hasArg("limit")) {
    const int requested = g_server.arg("limit").toInt();
    if (requested > 0) {
      limit = static_cast<size_t>(requested);
    }
  }
  g_server.send(200, "application/json", buildHistoryJson(limit));
}

bool validateUsersConfig(const UserAccount *users, String &message, String &hint) {
  if (users == nullptr) {
    message = "users payload missing";
    hint = "send all user rows again";
    return false;
  }

  for (size_t i = 0; i < kMaxUsers; ++i) {
    if (!users[i].enabled) {
      continue;
    }
    if (users[i].httpKey.length() > kTcpMaxTokenBytes) {
      message = "http key too long";
      hint = String("user ") + String(i + 1) + " http key must be <= " + String(kTcpMaxTokenBytes) + " bytes";
      return false;
    }
    if (users[i].tcpKey.length() > kTcpMaxTokenBytes) {
      message = "tcp key too long";
      hint = String("user ") + String(i + 1) + " tcp key must be <= " + String(kTcpMaxTokenBytes) + " bytes";
      return false;
    }
    for (size_t j = i + 1; j < kMaxUsers; ++j) {
      if (!users[j].enabled) {
        continue;
      }
      if (!users[i].httpKey.isEmpty() && users[i].httpKey == users[j].httpKey) {
        message = "duplicate http key";
        hint = String("user ") + String(i + 1) + " and user " + String(j + 1) + " share the same http key";
        return false;
      }
      if (!users[i].tcpKey.isEmpty() && users[i].tcpKey == users[j].tcpKey) {
        message = "duplicate tcp key";
        hint = String("user ") + String(i + 1) + " and user " + String(j + 1) + " share the same tcp key";
        return false;
      }
    }
  }

  return true;
}

void refreshTcpClientUsersAfterConfigChange() {
  for (size_t i = 0; i < kMaxTcpClients; ++i) {
    if (!isTcpClientOnline(g_tcpClients[i])) {
      continue;
    }
    if (g_tcpClients[i].userIndex >= 0) {
      if (!g_users[g_tcpClients[i].userIndex].enabled) {
        closeTcpClient(g_tcpClients[i], "user disabled from admin");
        continue;
      }
      g_tcpClients[i].userPriority = g_users[g_tcpClients[i].userIndex].priority;
    }
  }
}

void handleUsersGet() {
  if (!isOperationAuthorized()) {
    sendAdminUnauthorized();
    return;
  }
  g_server.sendHeader("Cache-Control", "no-store");
  g_server.send(200, "application/json", buildUsersJson());
}

void handleUsersUpdate() {
  if (!isOperationAuthorized()) {
    sendAdminUnauthorized();
    return;
  }

  UserAccount updatedUsers[kMaxUsers];
  for (size_t i = 0; i < kMaxUsers; ++i) {
    String prefix = String("user") + String(i);
    updatedUsers[i].enabled = parseBoolArgValue(g_server.arg(prefix + "Enabled"));
    updatedUsers[i].name = g_server.arg(prefix + "Name");
    updatedUsers[i].name.trim();
    if (updatedUsers[i].name.length() > 32U) {
      updatedUsers[i].name = updatedUsers[i].name.substring(0, 32);
    }
    updatedUsers[i].httpKey = g_server.arg(prefix + "HttpKey");
    updatedUsers[i].tcpKey = g_server.arg(prefix + "TcpKey");
    const int priority = g_server.arg(prefix + "Priority").toInt();
    updatedUsers[i].priority = static_cast<uint8_t>(priority < 0 ? 0 : (priority > 255 ? 255 : priority));
  }

  String message;
  String hint;
  if (!validateUsersConfig(updatedUsers, message, hint)) {
    String body;
    body.reserve(192);
    body += F("{\"ok\":false,\"message\":\"");
    body += escapeJson(message);
    body += F("\",\"hint\":\"");
    body += escapeJson(hint);
    body += F("\"}");
    g_server.send(422, "application/json", body);
    return;
  }

  for (size_t i = 0; i < kMaxUsers; ++i) {
    g_users[i] = updatedUsers[i];
  }

  const bool persistSettings = g_server.hasArg("persist") && parseBoolArgValue(g_server.arg("persist"));
  if (persistSettings) {
    saveSettings();
  }
  refreshTcpClientUsersAfterConfigChange();
  addLog("info", String("users updated from admin") + (persistSettings ? " / persisted" : " / memory-only"));

  String body;
  body.reserve(192);
  body += F("{\"ok\":true,\"message\":\"users updated\",\"persisted\":");
  body += persistSettings ? "true" : "false";
  body += F(",\"onlineClients\":");
  body += String(tcpOnlineClientCount());
  body += F("}");
  g_server.send(200, "application/json", body);
}

void handleTcpSessionDisconnect() {
  if (!isOperationAuthorized()) {
    sendAdminUnauthorized();
    return;
  }

  const uint32_t sessionId = static_cast<uint32_t>(g_server.arg("sessionId").toInt());
  const int slotIndex = findTcpClientSlotBySession(sessionId);
  if (sessionId == 0U || slotIndex < 0) {
    sendJsonMessage(404, false, "tcp session not found");
    return;
  }

  closeTcpClient(g_tcpClients[slotIndex], String("closed from admin: session=") + String(sessionId));
  sendJsonMessage(200, true, String("tcp session closed: ") + String(sessionId));
}

void handleHistoryClear() {
  if (!isOperationAuthorized()) {
    sendAdminUnauthorized();
    return;
  }
  clearHistory();
  addLog("info", "upload history cleared from admin");
  sendJsonMessage(200, true, "history cleared");
}

void handleLogsClear() {
  if (!isOperationAuthorized()) {
    sendAdminUnauthorized();
    return;
  }
  clearLogs();
  addLog("info", "log buffer cleared from admin");
  sendJsonMessage(200, true, "logs cleared");
}

void handleConfigUpdate() {
  if (!isOperationAuthorized()) {
    sendAdminUnauthorized();
    return;
  }

  const uint16_t previousTcpPort = g_settings.tcpStreamPort;
  const bool previousWifiPowerSave = g_settings.wifiPowerSave;
  const uint8_t previousWifiTxPowerQuarterDbm = g_settings.wifiTxPowerQuarterDbm;
  const bool previousWifiAutoReconnect = g_settings.wifiAutoReconnect;

  uint32_t maxUploadKb = g_server.arg("maxUploadKb").toInt();
  if (maxUploadKb < 64U) {
    maxUploadKb = 64U;
  }
  if (maxUploadKb > 8192U) {
    maxUploadKb = 8192U;
  }
  g_settings.maxUploadBytes = maxUploadKb * 1024U;

  if (g_server.hasArg("backgroundColor")) {
    g_settings.backgroundColor = hexToColor565(g_server.arg("backgroundColor"));
  }
  if (g_server.hasArg("wifiPowerSave")) {
    g_settings.wifiPowerSave = parseWifiPowerSave(g_server.arg("wifiPowerSave"));
  }
  if (g_server.hasArg("wifiTxPowerQuarterDbm")) {
    g_settings.wifiTxPowerQuarterDbm = normalizeWifiTxPowerQuarterDbm(g_server.arg("wifiTxPowerQuarterDbm").toInt());
  }
  if (g_server.hasArg("wifiAutoReconnect")) {
    g_settings.wifiAutoReconnect = parseBoolArgValue(g_server.arg("wifiAutoReconnect"));
  }

  uint32_t maxImageWidth = g_server.arg("maxImageWidth").toInt();
  if (maxImageWidth < kScreenWidth) {
    maxImageWidth = kScreenWidth;
  }
  if (maxImageWidth > kMaxAcceptedJpegDimension) {
    maxImageWidth = kMaxAcceptedJpegDimension;
  }
  g_settings.maxImageWidth = static_cast<uint16_t>(maxImageWidth);

  uint32_t maxImageHeight = g_server.arg("maxImageHeight").toInt();
  if (maxImageHeight < kScreenHeight) {
    maxImageHeight = kScreenHeight;
  }
  if (maxImageHeight > kMaxAcceptedJpegDimension) {
    maxImageHeight = kMaxAcceptedJpegDimension;
  }
  g_settings.maxImageHeight = static_cast<uint16_t>(maxImageHeight);

  uint32_t maxImagePixels = g_server.arg("maxImagePixels").toInt();
  const uint32_t minPixels = static_cast<uint32_t>(kScreenWidth) * static_cast<uint32_t>(kScreenHeight);
  if (maxImagePixels < minPixels) {
    maxImagePixels = minPixels;
  }
  const uint32_t hardPixelLimit =
      static_cast<uint32_t>(kMaxAcceptedJpegDimension) * static_cast<uint32_t>(kMaxAcceptedJpegDimension);
  if (maxImagePixels > hardPixelLimit) {
    maxImagePixels = hardPixelLimit;
  }
  g_settings.maxImagePixels = maxImagePixels;

  uint32_t timeoutSec = g_server.arg("imageTimeoutSec").toInt();
  if (timeoutSec > 86400U) {
    timeoutSec = 86400U;
  }
  g_settings.imageTimeoutSec = timeoutSec;
  uint32_t standbyTimeoutSec = g_server.arg("standbyTimeoutSec").toInt();
  if (standbyTimeoutSec > 86400U) {
    standbyTimeoutSec = 86400U;
  }
  g_settings.standbyTimeoutSec = standbyTimeoutSec;
  if (g_server.hasArg("standbyAction")) {
    g_settings.standbyAction = parseStandbyAction(g_server.arg("standbyAction"));
  }
  uint32_t tcpStreamPort = g_server.arg("tcpStreamPort").toInt();
  if (tcpStreamPort < 1024U) {
    tcpStreamPort = kDefaultTcpStreamPort;
  }
  if (tcpStreamPort > 65535U) {
    tcpStreamPort = 65535U;
  }
  g_settings.tcpStreamPort = static_cast<uint16_t>(tcpStreamPort);
  uint32_t tcpIdleTimeoutSec = g_server.arg("tcpIdleTimeoutSec").toInt();
  if (tcpIdleTimeoutSec < 5U) {
    tcpIdleTimeoutSec = 5U;
  }
  if (tcpIdleTimeoutSec > 3600U) {
    tcpIdleTimeoutSec = 3600U;
  }
  g_settings.tcpIdleTimeoutSec = static_cast<uint16_t>(tcpIdleTimeoutSec);
  g_settings.clearBeforeDraw = g_server.hasArg("clearBeforeDraw") && parseBoolArgValue(g_server.arg("clearBeforeDraw"));
  g_settings.keepImageOnTimeout =
      g_server.hasArg("keepImageOnTimeout") && parseBoolArgValue(g_server.arg("keepImageOnTimeout"));
  g_settings.requireJpegMime =
      g_server.hasArg("requireJpegMime") && parseBoolArgValue(g_server.arg("requireJpegMime"));
  g_settings.requireJpegExtension =
      g_server.hasArg("requireJpegExtension") && parseBoolArgValue(g_server.arg("requireJpegExtension"));
  g_settings.preserveImageOnError =
      g_server.hasArg("preserveImageOnError") && parseBoolArgValue(g_server.arg("preserveImageOnError"));
  g_settings.tcpDiscardLowerPriorityFrames = !(g_server.hasArg("tcpDiscardLowerPriorityFrames") &&
                                              !parseBoolArgValue(g_server.arg("tcpDiscardLowerPriorityFrames")));
  const bool persistSettings = g_server.hasArg("persist") && parseBoolArgValue(g_server.arg("persist"));
  if (persistSettings) {
    saveSettings();
  }
  addLog("info", String("settings updated: timeout=") + String(g_settings.imageTimeoutSec) + "s, standby=" +
                     String(g_settings.standbyTimeoutSec) + "s, uploadLimit=" +
                     String(g_settings.maxUploadBytes) + " bytes, tcp=" + String(g_settings.tcpStreamPort) +
                     ", wifi_ps=" + wifiPowerSaveCode(g_settings.wifiPowerSave) + ", wifi_tx=" +
                     wifiTxPowerText(g_settings.wifiTxPowerQuarterDbm) +
                     (persistSettings ? " / persisted" : " / memory-only"));

  WiFi.setAutoReconnect(g_settings.wifiAutoReconnect);
  bool wifiReconnectScheduled = false;
  if (previousWifiPowerSave != g_settings.wifiPowerSave) {
    esp_wifi_set_ps(g_settings.wifiPowerSave ? WIFI_PS_MIN_MODEM : WIFI_PS_NONE);
  }
  if (previousWifiTxPowerQuarterDbm != g_settings.wifiTxPowerQuarterDbm) {
    esp_wifi_set_max_tx_power(g_settings.wifiTxPowerQuarterDbm);
  }
  if (previousWifiAutoReconnect != g_settings.wifiAutoReconnect) {
    wifiReconnectScheduled = wifiReconnectScheduled || (WiFi.status() != WL_CONNECTED && g_settings.wifiAutoReconnect);
  }

  if (g_settings.tcpStreamPort != previousTcpPort) {
    restartTcpStreamServer();
  }

  refreshDisplayState(true);

  String body;
  body.reserve(256);
  body += F("{\"ok\":true,\"message\":\"settings updated\",\"persisted\":");
  body += persistSettings ? "true" : "false";
  body += F(",\"timeoutPolicy\":\"");
  body += escapeJson(timeoutPolicyText());
  body += F("\",\"standbyPolicy\":\"");
  body += escapeJson(standbyPolicyText());
  body += F("\",\"standbyAction\":\"");
  body += escapeJson(standbyActionCode(g_settings.standbyAction));
  body += F("\",\"wifiPowerSave\":\"");
  body += escapeJson(wifiPowerSaveCode(g_settings.wifiPowerSave));
  body += F("\",\"wifiTxPowerText\":\"");
  body += escapeJson(wifiTxPowerText(g_settings.wifiTxPowerQuarterDbm));
  body += F("\",\"wifiAutoReconnect\":");
  body += g_settings.wifiAutoReconnect ? "true" : "false";
  body += F(",\"wifiReconnectScheduled\":");
  body += wifiReconnectScheduled ? "true" : "false";
  body += F(",\"tcpStreamPort\":");
  body += String(g_settings.tcpStreamPort);
  body += F(",\"tcpIdleTimeoutSec\":");
  body += String(g_settings.tcpIdleTimeoutSec);
  body += F(",\"tcpLowerPriorityMode\":\"");
  body += escapeJson(tcpLowerPriorityModeLabel());
  body += F("\"}");
  g_server.send(200, "application/json", body);
}

void handleSecurityUpdate() {
  if (!isOperationAuthorized()) {
    sendAdminUnauthorized();
    return;
  }

  const String previousWifiSsid = g_settings.wifiSsid;
  const String previousWifiPassword = g_settings.wifiPassword;
  const String previousWifiHostname = g_settings.wifiHostname;
  const String previousAdminPassword = g_settings.adminPassword;

  if (g_server.hasArg("wifiSsid")) {
    g_settings.wifiSsid = g_server.arg("wifiSsid");
    g_settings.wifiSsid.trim();
  }
  if (g_server.hasArg("wifiPassword")) {
    g_settings.wifiPassword = g_server.arg("wifiPassword");
  }
  if (g_server.hasArg("wifiHostname")) {
    g_settings.wifiHostname = normalizedWifiHostname(g_server.arg("wifiHostname"));
  }
  if (g_server.hasArg("adminPassword")) {
    g_settings.adminPassword = g_server.arg("adminPassword");
    g_settings.adminPassword.trim();
  }

  const bool persistSettings = g_server.hasArg("persist") && parseBoolArgValue(g_server.arg("persist"));
  if (persistSettings) {
    saveSecuritySettings();
  }

  bool wifiReconnectScheduled = false;
  const bool wifiCredentialsChanged =
      previousWifiSsid != g_settings.wifiSsid || previousWifiPassword != g_settings.wifiPassword;
  const bool wifiHostnameChanged = previousWifiHostname != g_settings.wifiHostname;
  if (wifiCredentialsChanged || wifiHostnameChanged) {
    g_pendingWifiReconnect = true;
    wifiReconnectScheduled = true;
  }

  addLog("info", String("security updated: ssid=") + configuredWifiSsidText() + ", host=" + g_settings.wifiHostname +
                     ", admin=" + (g_settings.adminPassword.isEmpty() ? "disabled" : "configured") +
                     (persistSettings ? " / persisted" : " / memory-only"));

  refreshDisplayState(true);

  String body;
  body.reserve(256);
  body += F("{\"ok\":true,\"message\":\"security updated\",\"persisted\":");
  body += persistSettings ? "true" : "false";
  body += F(",\"wifiSsid\":\"");
  body += escapeJson(g_settings.wifiSsid);
  body += F("\",\"wifiHostname\":\"");
  body += escapeJson(g_settings.wifiHostname);
  body += F("\",\"adminPasswordConfigured\":");
  body += g_settings.adminPassword.isEmpty() ? "false" : "true";
  body += F(",\"adminPasswordChanged\":");
  body += previousAdminPassword != g_settings.adminPassword ? "true" : "false";
  body += F(",\"wifiReconnectScheduled\":");
  body += wifiReconnectScheduled ? "true" : "false";
  body += F("}");
  g_server.send(200, "application/json", body);
}

String performClearImageAction(const String &sourceTag) {
  clearCurrentImageMemory();
  clearSelfTestMode();
  g_runtime.lastUploadFileName = "";
  g_runtime.lastImageAtMs = 0;
  g_runtime.standbyReferenceAtMs = millis();
  g_runtime.timeoutActive = false;
  g_runtime.standbyActive = false;
  updateCurrentImageMetadata();
  clearLastError();
  restoreActiveBacklight();
  setStatus(F("Image cleared"));
  addLog("info", String("image cleared via ") + sourceTag);
  addHistory("cleared", "current.jpg", 0, 0, 0, String("screen cleared from ") + sourceTag);
  refreshDisplayState(true);
  return "screen cleared";
}

String performRepaintAction(const String &sourceTag) {
  const unsigned long startedAtMs = millis();
  refreshDisplayState(true);
  recordTimingStat(g_perf.repaint, millis() - startedAtMs);
  addLog("info", String("screen repainted via ") + sourceTag);
  return "screen repainted";
}

void handleClearImage() {
  if (!isOperationAuthorized()) {
    sendAdminUnauthorized();
    return;
  }
  sendJsonMessage(200, true, performClearImageAction("http"));
}

void handleRepaint() {
  if (!isOperationAuthorized()) {
    sendAdminUnauthorized();
    return;
  }
  sendJsonMessage(200, true, performRepaintAction("http"));
}

void handleReboot() {
  if (!isOperationAuthorized()) {
    sendAdminUnauthorized();
    return;
  }

  g_pendingRestartAtMs = millis() + kPendingRestartDelayMs;
  setStatus(F("Restart scheduled"));
  addLog("warn", "device restart scheduled from API");
  drawStatusScreen(kProjectName, "Restart scheduled", "Device will reboot in about 1.5 seconds", g_display->color565(185, 94, 10));
  sendJsonMessage(200, true, "device will restart");
}

void handleSelfTestPattern() {
  if (!isOperationAuthorized()) {
    sendAdminUnauthorized();
    return;
  }

  const String pattern = normalizeSelfTestPattern(g_server.arg("pattern"));
  if (pattern.isEmpty()) {
    sendJsonMessage(400, false, "unknown self test pattern");
    return;
  }

  if (pattern == "off") {
    clearSelfTestMode();
    refreshDisplayState(true);
    addLog("info", "self-test mode cleared");
    sendJsonMessage(200, true, "self-test cleared");
    return;
  }

  if (!drawSelfTestPattern(pattern)) {
    sendJsonMessage(500, false, "failed to draw self test");
    return;
  }

  addLog("info", String("self-test pattern displayed: ") + pattern);
  sendJsonMessage(200, true, String("self-test displayed: ") + pattern);
}

void handleUploadRequestFinished() {
  String body;
  body.reserve(384);
  body += F("{\"ok\":");
  body += ((g_uploadState.responseCode >= 200 && g_uploadState.responseCode < 300) ? "true" : "false");
  body += F(",\"message\":\"");
  body += escapeJson(g_uploadState.responseMessage);
  body += F("\",\"hint\":\"");
  body += escapeJson(g_uploadState.responseHint);
  body += F("\",\"stage\":\"");
  body += escapeJson(g_uploadState.responseStage);
  body += F("\",\"bytes\":");
  body += String(g_uploadState.bytesWritten);
  body += F(",\"fileName\":\"");
  body += escapeJson(g_uploadState.fileName);
  body += F("\",\"validateMs\":");
  body += String(g_uploadState.validateMs);
  body += F(",\"renderMs\":");
  body += String(g_uploadState.renderMs);
  body += F(",\"totalMs\":");
  body += String(g_uploadState.totalMs);
  body += F("}");

  const int code = g_uploadState.responseCode;
  resetUploadState();
  g_server.send(code, "application/json", body);
}

bool isAcceptedImageField(const String &fieldName) {
  return fieldName == "file" || fieldName == "image";
}

void handleUploadData() {
  HTTPUpload &upload = g_server.upload();

  switch (upload.status) {
    case UPLOAD_FILE_START: {
      resetUploadState(200, "upload started");
      setUploadResponse(200, "upload started", "", "receiving");
      clearSelfTestMode();
      g_uploadState.active = true;
      g_uploadState.fileName = normalizeUploadFileName(upload.filename);
      g_uploadState.fieldName = upload.name;
      addLog("info", String("upload started: ") + upload.filename + " field=" + upload.name + " type=" + upload.type);

      if (authorizeHttpRequest(true) == -2) {
        setUploadResponse(401, "unauthorized", "missing or invalid token", "auth");
        addHistory("rejected", upload.filename, 0, 0, 0, "unauthorized");
        drawErrorScreen("upload rejected", "missing or invalid token");
        return;
      }

      if (!isAcceptedImageField(upload.name)) {
        setUploadResponse(400, "use multipart field file or image", "field must be file or image", "request");
        addHistory("rejected", upload.filename, 0, 0, 0, "invalid upload field");
        drawErrorScreen("invalid upload field", "field must be file or image");
        return;
      }

      if (g_settings.requireJpegExtension && !hasAcceptedJpegExtension(upload.filename)) {
        setUploadResponse(415, "invalid file extension", "use .jpg or .jpeg", "request");
        addHistory("rejected", upload.filename, 0, 0, 0, "invalid file extension");
        drawErrorScreen("invalid file extension", "use .jpg or .jpeg");
        return;
      }

      if (g_settings.requireJpegMime && !hasAcceptedJpegMime(upload.type)) {
        setUploadResponse(415, "invalid content type", "send multipart image/jpeg", "request");
        addHistory("rejected", upload.filename, 0, 0, 0, "invalid content type");
        drawErrorScreen("invalid content type", "send multipart image/jpeg");
        return;
      }

      if (upload.totalSize > 0 && upload.totalSize > g_settings.maxUploadBytes) {
        setUploadResponse(413, "file too large", String("limit is ") + formatBytes(g_settings.maxUploadBytes), "receiving");
        addHistory("rejected", upload.filename, upload.totalSize, 0, 0, "file exceeds upload limit");
        drawErrorScreen("image too large", String("limit is ") + formatBytes(g_settings.maxUploadBytes));
        return;
      }

      g_uploadState.capacity = upload.totalSize > 0 ? upload.totalSize : g_settings.maxUploadBytes;
      if (largestAvailableImageBlock() < g_uploadState.capacity ||
          totalAvailableImageMemory() < (static_cast<size_t>(g_uploadState.capacity) + kDecodeSafetyReserveBytes)) {
        setUploadResponse(507, "insufficient memory for upload buffer", "reduce upload size or image dimensions",
                          "receiving");
        addHistory("rejected", upload.filename, g_uploadState.capacity, 0, 0, "insufficient upload buffer memory");
        drawErrorScreen("upload buffer unavailable", "reduce image size or upload limit");
        return;
      }

      g_uploadState.buffer = static_cast<uint8_t *>(allocateImageBuffer(g_uploadState.capacity));
      if (g_uploadState.buffer == nullptr) {
        setUploadResponse(507, "failed to allocate upload buffer", "reduce upload size or image dimensions", "receiving");
        addHistory("rejected", upload.filename, g_uploadState.capacity, 0, 0, "upload buffer allocation failed");
        drawErrorScreen("upload buffer unavailable", "reduce image size or upload limit");
        return;
      }
      markUploadBreadcrumb(UploadBreadcrumbStage::Receiving, g_uploadState.fileName, 0, "multipart upload started");
      break;
    }

    case UPLOAD_FILE_WRITE: {
      if (g_uploadState.buffer == nullptr || g_uploadState.responseCode != 200) {
        return;
      }

      if ((g_uploadState.bytesWritten + upload.currentSize) > g_settings.maxUploadBytes) {
        setUploadResponse(413, "file too large", String("limit is ") + formatBytes(g_settings.maxUploadBytes), "receiving");
        addHistory("rejected", g_uploadState.fileName, g_uploadState.bytesWritten + upload.currentSize, 0, 0,
                   "file exceeds upload limit");
        drawErrorScreen("image too large", String("limit is ") + formatBytes(g_settings.maxUploadBytes));
        clearUploadBreadcrumb();
        return;
      }

      if ((g_uploadState.bytesWritten + upload.currentSize) > g_uploadState.capacity) {
        setUploadResponse(500, "upload buffer overflow", "multipart size changed unexpectedly", "receiving");
        addHistory("failed", g_uploadState.fileName, g_uploadState.bytesWritten + upload.currentSize, 0, 0,
                   "upload buffer overflow");
        drawErrorScreen("upload buffer overflow", "multipart size exceeded reserved memory");
        clearUploadBreadcrumb();
        return;
      }

      memcpy(g_uploadState.buffer + g_uploadState.bytesWritten, upload.buf, upload.currentSize);
      g_uploadState.bytesWritten += upload.currentSize;
      markUploadBreadcrumb(UploadBreadcrumbStage::Receiving, g_uploadState.fileName, g_uploadState.bytesWritten,
                           "receiving multipart chunks");
      break;
    }

    case UPLOAD_FILE_END: {
      if (g_uploadState.responseCode != 200) {
        clearUploadBreadcrumb();
        return;
      }

      UploadProcessResult result =
          processIncomingImageBuffer(g_uploadState.buffer, g_uploadState.bytesWritten, g_uploadState.fileName, "http");
      setUploadResponse(result.code, result.message, result.hint, result.stage);
      g_uploadState.validateMs = result.validateMs;
      g_uploadState.renderMs = result.renderMs;
      g_uploadState.totalMs = result.totalMs;
      break;
    }

    case UPLOAD_FILE_ABORTED:
      clearUploadBreadcrumb();
      setUploadResponse(400, "upload aborted", "client disconnected before completion", "aborted");
      addLog("warn", String("upload aborted: ") + g_uploadState.fileName);
      addHistory("aborted", g_uploadState.fileName, g_uploadState.bytesWritten, 0, 0, "client disconnected");
      drawErrorScreen("upload aborted", "client disconnected before completion");
      break;
  }
}

void resetTcpClientFrame(TcpClientState &clientState) {
  freeImageMemory(clientState.buffer);
  memset(clientState.headerBuffer, 0, sizeof(clientState.headerBuffer));
  clientState.sinkPayloadOnly = false;
  clientState.stage = TcpReadStage::Header;
  clientState.headerBytes = 0U;
  clientState.request = TcpFrameRequest();
  clientState.bytesReceived = 0U;
  clientState.tokenBytesReceived = 0U;
  clientState.fileNameBytesReceived = 0U;
}

const char *tcpOpcodeLabel(TcpOpcode opcode) {
  switch (opcode) {
    case TcpOpcode::PushFrame:
      return "push_frame";
    case TcpOpcode::PingStatus:
      return "ping_status";
    case TcpOpcode::ClearImage:
      return "clear_image";
    case TcpOpcode::RepaintImage:
      return "repaint_image";
    case TcpOpcode::QueryAvailability:
      return "query_availability";
    default:
      return "none";
  }
}

const char *tcpCodecLabel(TcpCodec codec) {
  switch (codec) {
    case TcpCodec::Jpeg:
      return "jpeg";
    case TcpCodec::Rgb565Le:
      return "rgb565le";
    case TcpCodec::Rgb565LeRle:
      return "rgb565le_rle";
    case TcpCodec::Index8Rle:
      return "index8_rle";
    default:
      return "none";
  }
}

String buildTcpAckBodyJson(int code, const String &stage, const String &message, const String &hint) {
  String body;
  body.reserve(message.length() + hint.length() + stage.length() + 96U);
  body += F("{\"ok\":");
  body += (code >= 200 && code < 300) ? "true" : "false";
  body += F(",\"code\":");
  body += String(code);
  body += F(",\"stage\":\"");
  body += escapeJson(stage);
  body += F("\",\"message\":\"");
  body += escapeJson(message);
  body += F("\",\"hint\":\"");
  body += escapeJson(hint);
  body += F("\"}");
  return body;
}

bool sendTcpFrameResponse(WiFiClient &client, TcpOpcode opcode, TcpCodec codec, uint32_t seq, int code,
                          const String &jsonBody, uint32_t framePayloadBytes, uint16_t width = 0,
                          uint16_t height = 0, uint32_t validateMs = 0, uint32_t renderMs = 0,
                          uint32_t totalMs = 0) {
  if (!client || !client.connected()) {
    return false;
  }

  const uint32_t bodyLength = static_cast<uint32_t>(jsonBody.length());
  uint8_t header[kTcpResponseHeaderSize] = {0};
  memcpy(header, kTcpAckMagic, sizeof(kTcpAckMagic));
  header[4] = kTcpProtocolVersionNumber;
  header[5] = kTcpResponseHeaderSize;
  header[6] = static_cast<uint8_t>(opcode);
  header[7] = static_cast<uint8_t>(codec);
  writeLittleEndian16(header + 8, static_cast<uint16_t>(code < 0 ? 0 : code));
  writeLittleEndian32(header + 10, seq);
  writeLittleEndian16(header + 14, width);
  writeLittleEndian16(header + 16, height);
  writeLittleEndian32(header + 18, framePayloadBytes);
  writeLittleEndian32(header + 22, bodyLength);
  writeLittleEndian32(header + 26, validateMs);
  writeLittleEndian32(header + 30, renderMs);
  writeLittleEndian32(header + 34, totalMs);

  client.write(header, sizeof(header));
  if (bodyLength > 0U) {
    client.write(reinterpret_cast<const uint8_t *>(jsonBody.c_str()), bodyLength);
  }
  return true;
}

bool parseTcpRequestHeader(const uint8_t *headerBytes, TcpFrameRequest &request, int &errorCode, String &errorMessage,
                           String &errorHint, String &errorStage) {
  if (headerBytes == nullptr) {
    errorCode = 400;
    errorMessage = "tcp header missing";
    errorHint = "send a complete 36-byte binary header";
    errorStage = "tcp_header";
    return false;
  }

  request.opcode = static_cast<TcpOpcode>(headerBytes[6]);
  request.codec = static_cast<TcpCodec>(headerBytes[7]);
  request.flags = readLittleEndian16(headerBytes + 8);
  request.seq = readLittleEndian32(headerBytes + 10);
  request.contentLength = readLittleEndian32(headerBytes + 14);
  request.imageWidth = readLittleEndian16(headerBytes + 18);
  request.imageHeight = readLittleEndian16(headerBytes + 20);
  request.paletteCount = readLittleEndian16(headerBytes + 22);
  request.tokenLength = readLittleEndian16(headerBytes + 24);
  request.fileNameLength = readLittleEndian16(headerBytes + 26);

  if (memcmp(headerBytes, kTcpFrameMagic, sizeof(kTcpFrameMagic)) != 0) {
    errorCode = 400;
    errorMessage = "invalid tcp frame magic";
    errorHint = "first 4 bytes must be ASCII EMF3";
    errorStage = "tcp_header";
    return false;
  }

  if (headerBytes[4] != kTcpProtocolVersionNumber) {
    errorCode = 400;
    errorMessage = "unsupported tcp protocol version";
    errorHint = "use binary protocol version 3";
    errorStage = "tcp_header";
    return false;
  }

  if (headerBytes[5] != kTcpRequestHeaderSize) {
    errorCode = 400;
    errorMessage = "unexpected tcp header size";
    errorHint = String("header_size must be ") + String(kTcpRequestHeaderSize);
    errorStage = "tcp_header";
    return false;
  }

  if (request.tokenLength > kTcpMaxTokenBytes) {
    errorCode = 431;
    errorMessage = "tcp token too large";
    errorHint = String("token_len must be <= ") + String(kTcpMaxTokenBytes);
    errorStage = "tcp_header";
    return false;
  }

  if (request.fileNameLength > kTcpMaxFileNameBytes) {
    errorCode = 431;
    errorMessage = "tcp file name too large";
    errorHint = String("file_name_len must be <= ") + String(kTcpMaxFileNameBytes);
    errorStage = "tcp_header";
    return false;
  }

  if (request.opcode == TcpOpcode::PushFrame) {
    if (request.contentLength == 0U) {
      errorCode = 400;
      errorMessage = "payload length missing";
      errorHint = "push_frame requires payload_len > 0";
      errorStage = "tcp_header";
      return false;
    }
    if (request.contentLength > g_settings.maxUploadBytes) {
      errorCode = 413;
      errorMessage = "file too large";
      errorHint = String("limit is ") + formatBytes(g_settings.maxUploadBytes);
      errorStage = "receiving";
      return false;
    }

    if (request.codec == TcpCodec::None || request.codec > TcpCodec::Index8Rle) {
      errorCode = 415;
      errorMessage = "unsupported tcp codec";
      errorHint = "codec must be 1=jpeg, 2=rgb565le, 3=rgb565le_rle, 4=index8_rle";
      errorStage = "tcp_header";
      return false;
    }

    if (request.codec == TcpCodec::Rgb565Le || request.codec == TcpCodec::Rgb565LeRle ||
        request.codec == TcpCodec::Index8Rle) {
      if (request.imageWidth == 0U || request.imageHeight == 0U) {
        errorCode = 400;
        errorMessage = "frame dimensions missing";
        errorHint = "set width and height in the binary header";
        errorStage = "tcp_header";
        return false;
      }
      if (request.imageWidth > g_settings.maxImageWidth || request.imageHeight > g_settings.maxImageHeight) {
        errorCode = 422;
        errorMessage = "frame dimensions exceed configured limit";
        errorHint = String("limit is ") + String(g_settings.maxImageWidth) + "x" + String(g_settings.maxImageHeight);
        errorStage = "validate";
        return false;
      }
      if ((static_cast<uint32_t>(request.imageWidth) * static_cast<uint32_t>(request.imageHeight)) > g_settings.maxImagePixels) {
        errorCode = 422;
        errorMessage = "frame pixel count exceeds configured limit";
        errorHint = String("limit is ") + String(g_settings.maxImagePixels) + " pixels";
        errorStage = "validate";
        return false;
      }
    }

    if (request.codec == TcpCodec::Rgb565Le) {
      const uint32_t expectedBytes =
          static_cast<uint32_t>(request.imageWidth) * static_cast<uint32_t>(request.imageHeight) * 2U;
      if (request.contentLength != expectedBytes) {
        errorCode = 422;
        errorMessage = "rgb565 frame size mismatch";
        errorHint = "payload_len must equal width*height*2";
        errorStage = "validate";
        return false;
      }
      if (request.paletteCount != 0U) {
        errorCode = 400;
        errorMessage = "palette_count is only valid for index8_rle";
        errorHint = "set palette_count to 0 for jpeg/rgb565/rgb565_rle";
        errorStage = "tcp_header";
        return false;
      }
    } else if (request.codec == TcpCodec::Rgb565LeRle) {
      if (request.paletteCount != 0U) {
        errorCode = 400;
        errorMessage = "palette_count is only valid for index8_rle";
        errorHint = "set palette_count to 0 for jpeg/rgb565/rgb565_rle";
        errorStage = "tcp_header";
        return false;
      }
    } else if (request.codec == TcpCodec::Index8Rle) {
      if (request.paletteCount == 0U || request.paletteCount > 256U) {
        errorCode = 400;
        errorMessage = "index8 rle palette count missing";
        errorHint = "palette_count must be between 1 and 256";
        errorStage = "tcp_header";
        return false;
      }
    } else if (request.codec == TcpCodec::Jpeg && request.paletteCount != 0U) {
      errorCode = 400;
      errorMessage = "palette_count is not valid for jpeg";
      errorHint = "set palette_count to 0 for jpeg";
      errorStage = "tcp_header";
      return false;
    }

    return true;
  }

  if (request.opcode == TcpOpcode::PingStatus || request.opcode == TcpOpcode::ClearImage ||
      request.opcode == TcpOpcode::RepaintImage || request.opcode == TcpOpcode::QueryAvailability) {
    if (request.contentLength != 0U) {
      errorCode = 400;
      errorMessage = "control frame payload must be empty";
      errorHint = "set payload_len to 0 for ping_status / clear_image / repaint_image / query_availability";
      errorStage = "tcp_header";
      return false;
    }
    if (request.codec != TcpCodec::None) {
      errorCode = 400;
      errorMessage = "control frame codec must be 0";
      errorHint = "set codec=0 for ping_status / clear_image / repaint_image / query_availability";
      errorStage = "tcp_header";
      return false;
    }
    return true;
  }

  errorCode = 404;
  errorMessage = "unknown tcp route";
  errorHint = "opcode must be 1=push_frame, 2=ping_status, 3=clear_image, 4=repaint_image, 5=query_availability";
  errorStage = "tcp_header";
  return false;
}

int highestTcpClientPriority() {
  int highest = 0;
  for (size_t i = 0; i < kMaxTcpClients; ++i) {
    if (isTcpClientOnline(g_tcpClients[i]) && static_cast<int>(g_tcpClients[i].userPriority) > highest) {
      highest = g_tcpClients[i].userPriority;
    }
  }
  return highest;
}

bool canTcpClientRender(const TcpClientState &clientState) {
  const int primaryIndex = findPrimaryTcpClientIndex();
  return primaryIndex >= 0 && g_tcpClients[primaryIndex].sessionId == clientState.sessionId;
}

String buildTcpAvailabilityJson(const TcpClientState &clientState) {
  String body;
  body.reserve(384);
  const int primaryIndex = findPrimaryTcpClientIndex();
  const bool available = canTcpClientRender(clientState);
  body += F("{\"available\":");
  body += available ? "true" : "false";
  body += F(",\"canRender\":");
  body += available ? "true" : "false";
  body += F(",\"shouldSendFrame\":");
  body += available ? "true" : "false";
  body += F(",\"queryRecommended\":true");
  body += F(",\"userPriority\":");
  body += String(clientState.userPriority);
  body += F(",\"highestPriority\":");
  body += String(highestTcpClientPriority());
  body += F(",\"onlineClients\":");
  body += String(tcpOnlineClientCount());
  body += F(",\"lowerPriorityMode\":\"");
  body += escapeJson(tcpLowerPriorityModeLabel());
  body += F("\",\"reason\":\"");
  body += escapeJson(available ? String("ready") : String("higher priority session is active"));
  body += F("\",\"activeUser\":\"");
  body += escapeJson((primaryIndex >= 0 && g_tcpClients[primaryIndex].userIndex >= 0)
                         ? userDisplayName(g_tcpClients[primaryIndex].userIndex)
                         : String(""));
  body += F("\",\"activeSessionId\":");
  body += String(primaryIndex >= 0 ? g_tcpClients[primaryIndex].sessionId : 0U);
  body += F(",\"activePriority\":");
  body += String(primaryIndex >= 0 ? g_tcpClients[primaryIndex].userPriority : 0U);
  body += F("}");
  return body;
}

bool prepareTcpFramePayload(TcpClientState &clientState) {
  if (hasAnyTcpUserKey()) {
    clientState.userIndex = findUserByTcpKey(clientState.request.token);
    if (clientState.userIndex < 0) {
      closeTcpClient(clientState, "tcp token rejected", true, 401, "unauthorized",
                     "token bytes must match one configured tcp user key", "auth");
      return false;
    }
    clientState.userPriority = g_users[clientState.userIndex].priority;
    markUserActivity(clientState.userIndex, "tcp", clientState.clientIp);
  } else {
    clientState.userIndex = -1;
    clientState.userPriority = 0U;
  }

  if (clientState.request.fileName.isEmpty()) {
    clientState.request.fileName = defaultTcpFileName(clientState.request.codec);
  } else {
    clientState.request.fileName = normalizeUploadFileName(clientState.request.fileName);
  }

  if (clientState.request.opcode != TcpOpcode::PushFrame) {
    handleCompletedTcpFrame(clientState);
    return false;
  }

  if (!canTcpClientRender(clientState)) {
    clientState.sinkPayloadOnly = true;
    clientState.stage = TcpReadStage::Payload;
    return true;
  }

  if (largestAvailableImageBlock() < clientState.request.contentLength ||
      totalAvailableImageMemory() <
          (static_cast<size_t>(clientState.request.contentLength) + kDecodeSafetyReserveBytes)) {
    closeTcpClient(clientState, "insufficient memory for tcp upload", true, 507, "insufficient memory for upload buffer",
                   "reduce upload size or image dimensions", "receiving");
    return false;
  }

  clientState.buffer =
      static_cast<uint8_t *>(allocateImageBuffer(static_cast<size_t>(clientState.request.contentLength)));
  if (clientState.buffer == nullptr) {
    closeTcpClient(clientState, "failed to allocate tcp upload buffer", true, 507, "failed to allocate upload buffer",
                   "reduce upload size or image dimensions", "receiving");
    return false;
  }

  clientState.stage = TcpReadStage::Payload;
  markUploadBreadcrumb(UploadBreadcrumbStage::Receiving, clientState.request.fileName, 0, "tcp frame receiving");
  return true;
}

void closeTcpClient(TcpClientState &clientState, const String &reason, bool sendErrorResponse, int code,
                    const String &message, const String &hint, const String &stage) {
  if (clientState.client && clientState.client.connected() && sendErrorResponse) {
    const String body = buildTcpAckBodyJson(code, stage, message, hint);
    sendTcpFrameResponse(clientState.client, clientState.request.opcode, clientState.request.codec, clientState.request.seq,
                         code, body, clientState.bytesReceived, clientState.request.imageWidth,
                         clientState.request.imageHeight);
    if (code >= 400 && (clientState.request.opcode == TcpOpcode::PushFrame || stage == "tcp_header" ||
                        stage == "auth" || stage == "validate")) {
      drawErrorScreen(message.isEmpty() ? String("tcp frame rejected") : message,
                      hint.isEmpty() ? String("check binary frame header and payload") : hint);
    }
  }

  if (!reason.isEmpty()) {
    addLog(code >= 400 ? "warn" : "info", String("tcp client closed: ") +
                                               (clientState.clientIp.isEmpty() ? String("-") : clientState.clientIp) +
                                               " / " + reason);
  }

  if (clientState.client) {
    clientState.client.clear();
    delay(5);
    clientState.client.stop();
  }
  clientState.client = WiFiClient();
  clientState.connected = false;
  clientState.sessionId = 0U;
  clientState.userIndex = -1;
  clientState.userPriority = 0U;
  clientState.clientIp = "";
  clientState.clientConnectedAtMs = 0;
  clientState.lastActivityAtMs = 0;
  clientState.lastFrameAtMs = 0;
  clientState.completedFrames = 0U;
  clientState.discardedFrames = 0U;
  resetTcpClientFrame(clientState);
}

void restartTcpStreamServer() {
  for (size_t i = 0; i < kMaxTcpClients; ++i) {
    if (g_tcpClients[i].connected) {
      closeTcpClient(g_tcpClients[i], "restarting tcp stream server");
    }
  }
  if (g_tcpStreamServer != nullptr) {
    g_tcpStreamServer->close();
    delete g_tcpStreamServer;
    g_tcpStreamServer = nullptr;
  }
  g_tcpStreamServer = new WiFiServer(g_settings.tcpStreamPort);
  g_tcpStreamServer->begin();
  addLog("info", String("tcp stream server listening on ") + String(g_settings.tcpStreamPort));
}

void handleCompletedTcpFrame(TcpClientState &clientState) {
  const TcpOpcode opcode = clientState.request.opcode;
  const TcpCodec codec = clientState.request.codec;
  const uint32_t seq = clientState.request.seq;
  const String fileName = normalizeUploadFileName(clientState.request.fileName);
  String responseMessage;
  String responseHint;
  String responseStage = "complete";
  String responseBody;
  int responseCode = 200;
  uint32_t responseBytes = 0U;
  uint16_t responseWidth = 0U;
  uint16_t responseHeight = 0U;
  uint32_t validateMs = 0U;
  uint32_t renderMs = 0U;
  uint32_t totalMs = 0U;

  if (opcode == TcpOpcode::PushFrame) {
    if (!canTcpClientRender(clientState)) {
      responseCode = g_settings.tcpDiscardLowerPriorityFrames ? 200 : 409;
      responseMessage = g_settings.tcpDiscardLowerPriorityFrames ? "frame discarded by higher priority client"
                                                                 : "frame rejected by higher priority client";
      responseHint = "call query_availability before sending the next frame";
      responseStage = g_settings.tcpDiscardLowerPriorityFrames ? "discarded" : "busy";
      responseBytes = clientState.request.contentLength;
      responseWidth = clientState.request.imageWidth;
      responseHeight = clientState.request.imageHeight;
      clientState.discardedFrames += 1U;
      clearUploadBreadcrumb();
    } else {
      UploadProcessResult result;
      if (codec == TcpCodec::Rgb565Le) {
        result = processIncomingRgb565Buffer(clientState.buffer, clientState.request.contentLength,
                                             clientState.request.imageWidth, clientState.request.imageHeight, fileName, "tcp");
      } else if (codec == TcpCodec::Rgb565LeRle) {
        result = processIncomingRgb565RleBuffer(clientState.buffer, clientState.request.contentLength,
                                                clientState.request.imageWidth, clientState.request.imageHeight, fileName,
                                                "tcp");
      } else if (codec == TcpCodec::Index8Rle) {
        result = processIncomingIndex8RleBuffer(clientState.buffer, clientState.request.contentLength,
                                                clientState.request.imageWidth, clientState.request.imageHeight,
                                                clientState.request.paletteCount, fileName, "tcp");
      } else {
        result = processIncomingImageBuffer(clientState.buffer, clientState.request.contentLength, fileName, "tcp");
      }
      responseCode = result.code;
      responseMessage = result.message;
      responseHint = result.hint;
      responseStage = result.stage;
      responseBytes = result.bytes;
      responseWidth = result.width;
      responseHeight = result.height;
      validateMs = result.validateMs;
      renderMs = result.renderMs;
      totalMs = result.totalMs;
    }
  } else if (opcode == TcpOpcode::PingStatus) {
    responseBody = buildStatusJson();
    responseStage = "status";
  } else if (opcode == TcpOpcode::ClearImage) {
    responseMessage = performClearImageAction("tcp");
  } else if (opcode == TcpOpcode::RepaintImage) {
    responseMessage = performRepaintAction("tcp");
  } else if (opcode == TcpOpcode::QueryAvailability) {
    responseBody = buildTcpAvailabilityJson(clientState);
    responseStage = "availability";
  } else {
    responseCode = 404;
    responseMessage = "unknown tcp opcode";
    responseHint = "opcode must be 1=push_frame, 2=ping_status, 3=clear_image, 4=repaint_image, 5=query_availability";
    responseStage = "tcp_header";
  }

  if (responseBody.isEmpty()) {
    responseBody = buildTcpAckBodyJson(responseCode, responseStage, responseMessage, responseHint);
  }
  sendTcpFrameResponse(clientState.client, opcode, codec, seq, responseCode, responseBody, responseBytes, responseWidth,
                       responseHeight, validateMs, renderMs, totalMs);
  clientState.completedFrames += 1U;
  clientState.lastFrameAtMs = millis();
  resetTcpClientFrame(clientState);
}

int findFreeTcpClientSlot() {
  for (size_t i = 0; i < kMaxTcpClients; ++i) {
    if (!g_tcpClients[i].connected) {
      return static_cast<int>(i);
    }
  }
  return -1;
}

int findTcpClientSlotBySession(uint32_t sessionId) {
  for (size_t i = 0; i < kMaxTcpClients; ++i) {
    if (g_tcpClients[i].connected && g_tcpClients[i].sessionId == sessionId) {
      return static_cast<int>(i);
    }
  }
  return -1;
}

int findTcpClientSlotByIp(const IPAddress &ip) {
  for (size_t i = 0; i < kMaxTcpClients; ++i) {
    if (isTcpClientOnline(g_tcpClients[i]) && g_tcpClients[i].client.remoteIP() == ip) {
      return static_cast<int>(i);
    }
  }
  return -1;
}

void handleTcpStreamServer() {
  if (g_tcpStreamServer == nullptr) {
    return;
  }

  WiFiClient incomingClient = g_tcpStreamServer->accept();
  if (incomingClient) {
    incomingClient.setNoDelay(true);
    int slotIndex = findFreeTcpClientSlot();
    if (slotIndex < 0) {
      const int sameIpSlot = findTcpClientSlotByIp(incomingClient.remoteIP());
      if (sameIpSlot >= 0) {
        addLog("info", String("tcp client replaced by reconnect: ") + incomingClient.remoteIP().toString());
        closeTcpClient(g_tcpClients[sameIpSlot], "replaced by same-ip reconnect");
        slotIndex = sameIpSlot;
      }
    }
    if (slotIndex < 0) {
      addLog("warn", String("tcp client rejected as busy: ") + incomingClient.remoteIP().toString());
      sendTcpFrameResponse(
          incomingClient, TcpOpcode::None, TcpCodec::None, 0U, 503,
          buildTcpAckBodyJson(503, "tcp", "tcp stream busy",
                              "tcp client slots are full; disconnect another session or reconnect from the same sender ip"),
          0U);
      incomingClient.clear();
      delay(5);
      incomingClient.stop();
    } else {
      TcpClientState &clientState = g_tcpClients[slotIndex];
      clientState.client = incomingClient;
      clientState.connected = true;
      clientState.sessionId = g_nextTcpSessionId++;
      clientState.userIndex = -1;
      clientState.userPriority = 0U;
      clientState.clientIp = clientState.client.remoteIP().toString();
      clientState.clientConnectedAtMs = millis();
      clientState.lastActivityAtMs = millis();
      clientState.lastFrameAtMs = 0U;
      clientState.completedFrames = 0U;
      clientState.discardedFrames = 0U;
      resetTcpClientFrame(clientState);
      addLog("info", String("tcp client connected: ") + clientState.clientIp + ":" + String(g_settings.tcpStreamPort) +
                         " session=" + String(clientState.sessionId));
    }
  }

  for (size_t i = 0; i < kMaxTcpClients; ++i) {
    TcpClientState &clientState = g_tcpClients[i];
    if (!clientState.connected) {
      continue;
    }
    if (!(clientState.client && clientState.client.connected())) {
      closeTcpClient(clientState, "tcp peer disconnected");
      continue;
    }
    if (clientState.lastActivityAtMs != 0 &&
        (millis() - clientState.lastActivityAtMs) >
            (static_cast<unsigned long>(g_settings.tcpIdleTimeoutSec) * 1000UL)) {
      closeTcpClient(clientState, "idle timeout", true, 408, "tcp idle timeout",
                     String("send data within ") + String(g_settings.tcpIdleTimeoutSec) + " seconds", "timeout");
      continue;
    }

    size_t processedBytes = 0U;
    while (clientState.client.available() > 0 && processedBytes < kTcpPerClientReadBudgetBytes) {
      if (clientState.stage == TcpReadStage::Payload && clientState.bytesReceived < clientState.request.contentLength) {
        const size_t remaining = static_cast<size_t>(clientState.request.contentLength - clientState.bytesReceived);
        const size_t available = static_cast<size_t>(clientState.client.available());
        size_t chunkBytes = remaining;
        if (chunkBytes > available) {
          chunkBytes = available;
        }
        const size_t remainingBudget = kTcpPerClientReadBudgetBytes - processedBytes;
        if (chunkBytes > remainingBudget) {
          chunkBytes = remainingBudget;
        }
        if (chunkBytes > kTcpPayloadReadChunkBytes) {
          chunkBytes = kTcpPayloadReadChunkBytes;
        }
        if (chunkBytes == 0U) {
          break;
        }

        clientState.lastActivityAtMs = millis();
        if (clientState.buffer == nullptr && !clientState.sinkPayloadOnly && clientState.request.contentLength > 0U) {
          closeTcpClient(clientState, "tcp frame missing buffer", true, 500, "upload buffer missing",
                         "retry the tcp frame", "receiving");
          break;
        }

        int bytesRead = 0;
        if (clientState.sinkPayloadOnly) {
          uint8_t discardBuffer[kTcpPayloadReadChunkBytes];
          bytesRead = clientState.client.read(discardBuffer, chunkBytes);
        } else {
          bytesRead = clientState.client.read(clientState.buffer + clientState.bytesReceived, chunkBytes);
        }

        if (bytesRead <= 0) {
          break;
        }

        clientState.bytesReceived += static_cast<uint32_t>(bytesRead);
        processedBytes += static_cast<size_t>(bytesRead);
        if (!clientState.sinkPayloadOnly && (clientState.bytesReceived % 16384U) == 0U) {
          markUploadBreadcrumb(UploadBreadcrumbStage::Receiving, clientState.request.fileName, clientState.bytesReceived,
                               "tcp frame receiving");
        }
        if (clientState.bytesReceived >= clientState.request.contentLength) {
          handleCompletedTcpFrame(clientState);
          if (!clientState.connected) {
            break;
          }
        }
        continue;
      }

      const int raw = clientState.client.read();
      if (raw < 0) {
        break;
      }

      const uint8_t byteValue = static_cast<uint8_t>(raw);
      clientState.lastActivityAtMs = millis();
      processedBytes += 1U;

      if (clientState.stage == TcpReadStage::Header) {
        if (clientState.headerBytes >= sizeof(clientState.headerBuffer)) {
          closeTcpClient(clientState, "tcp header overflow", true, 400, "tcp header overflow",
                         "send exactly one fixed-size binary header per frame", "tcp_header");
          break;
        }

        clientState.headerBuffer[clientState.headerBytes++] = byteValue;
        if (clientState.headerBytes < sizeof(clientState.headerBuffer)) {
          continue;
        }

        int errorCode = 500;
        String errorMessage;
        String errorHint;
        String errorStage;
        if (!parseTcpRequestHeader(clientState.headerBuffer, clientState.request, errorCode, errorMessage, errorHint,
                                   errorStage)) {
          closeTcpClient(clientState, "tcp header rejected", true, errorCode, errorMessage, errorHint, errorStage);
          break;
        }
        clientState.request.token.reserve(clientState.request.tokenLength);
        clientState.request.fileName.reserve(clientState.request.fileNameLength);
        if (clientState.request.tokenLength > 0U) {
          clientState.stage = TcpReadStage::Token;
        } else if (clientState.request.fileNameLength > 0U) {
          clientState.stage = TcpReadStage::FileName;
        } else if (!prepareTcpFramePayload(clientState)) {
          if (!clientState.connected) {
            break;
          }
        }
        continue;
      }

      if (clientState.stage == TcpReadStage::Token) {
        clientState.request.token += static_cast<char>(byteValue);
        clientState.tokenBytesReceived += 1U;
        if (clientState.tokenBytesReceived < clientState.request.tokenLength) {
          continue;
        }
        if (clientState.request.fileNameLength > 0U) {
          clientState.stage = TcpReadStage::FileName;
        } else if (!prepareTcpFramePayload(clientState)) {
          if (!clientState.connected) {
            break;
          }
        }
        continue;
      }

      if (clientState.stage == TcpReadStage::FileName) {
        clientState.request.fileName += static_cast<char>(byteValue);
        clientState.fileNameBytesReceived += 1U;
        if (clientState.fileNameBytesReceived < clientState.request.fileNameLength) {
          continue;
        }
        if (!prepareTcpFramePayload(clientState)) {
          if (!clientState.connected) {
            break;
          }
        }
        continue;
      }

      if (clientState.bytesReceived < clientState.request.contentLength) {
        continue;
      }
    }
  }
}

void handleFirmwareUpdateFinished() {
  String body;
  body.reserve(256);
  body += F("{\"ok\":");
  body += ((g_updateState.responseCode >= 200 && g_updateState.responseCode < 300) ? "true" : "false");
  body += F(",\"message\":\"");
  body += escapeJson(g_updateState.responseMessage);
  body += F("\",\"bytes\":");
  body += String(g_updateState.bytesWritten);
  body += F("}");

  const bool success = g_updateState.success;
  const int code = g_updateState.responseCode;
  resetFirmwareUpdateState();
  g_server.send(code, "application/json", body);

  if (success) {
    g_pendingRestartAtMs = millis() + kPendingRestartDelayMs;
  } else {
    refreshDisplayState(true);
  }
}

void handleFirmwareUpdateData() {
  HTTPUpload &upload = g_server.upload();

  switch (upload.status) {
    case UPLOAD_FILE_START: {
      resetFirmwareUpdateState(200, "firmware upload started");
      clearSelfTestMode();
      g_updateState.active = true;
      g_updateState.fileName = upload.filename;
      addLog("info", String("firmware update started: ") + upload.filename);

      if (!isOperationAuthorized()) {
        g_updateState.responseCode = 401;
        g_updateState.responseMessage = "admin unauthorized";
        drawErrorScreen("firmware update rejected", "invalid admin password");
        return;
      }

      if (upload.name != "firmware") {
        g_updateState.responseCode = 400;
        g_updateState.responseMessage = "use multipart field firmware";
        drawErrorScreen("invalid firmware field", "field must be firmware");
        return;
      }

      if (!Update.begin(UPDATE_SIZE_UNKNOWN)) {
        g_updateState.responseCode = 500;
        g_updateState.responseMessage = String("update begin failed: ") + String(Update.getError());
        drawErrorScreen("firmware update init failed", String("Update error ") + Update.getError());
        return;
      }

      drawUpdateScreen("Updating firmware", 0);
      break;
    }

    case UPLOAD_FILE_WRITE: {
      if (g_updateState.responseCode != 200) {
        return;
      }

      const size_t written = Update.write(upload.buf, upload.currentSize);
      if (written != upload.currentSize) {
        g_updateState.responseCode = 500;
        g_updateState.responseMessage = String("firmware write failed: ") + String(Update.getError());
        Update.abort();
        drawErrorScreen("firmware write failed", String("Update error ") + Update.getError());
        return;
      }

      g_updateState.bytesWritten += written;
      if ((g_updateState.bytesWritten % (128U * 1024U)) < upload.currentSize) {
        drawUpdateScreen("Updating firmware", g_updateState.bytesWritten);
      }
      break;
    }

    case UPLOAD_FILE_END: {
      if (g_updateState.responseCode != 200) {
        Update.abort();
        return;
      }

      if (!Update.end(true)) {
        g_updateState.responseCode = 500;
        g_updateState.responseMessage = String("firmware finalize failed: ") + String(Update.getError());
        drawErrorScreen("firmware finalize failed", String("Update error ") + Update.getError());
        return;
      }

      g_updateState.success = true;
      g_updateState.responseMessage = "firmware updated, restarting";
      setStatus(F("Firmware update completed"));
      addLog("info", String("firmware updated successfully: ") + g_updateState.fileName);
      drawStatusScreen(kProjectName, "Firmware updated", "Restarting device...", g_display->color565(24, 118, 62));
      break;
    }

    case UPLOAD_FILE_ABORTED:
      Update.abort();
      g_updateState.responseCode = 400;
      g_updateState.responseMessage = "firmware upload aborted";
      addLog("warn", String("firmware upload aborted: ") + g_updateState.fileName);
      drawErrorScreen("firmware upload aborted", "client disconnected before completion");
      break;
  }
}

void handleNotFound() {
  if (trySendEmbeddedWebAsset(g_server.uri())) {
    return;
  }
  g_server.send(404, "application/json", "{\"ok\":false,\"message\":\"not found\"}");
}

void setupWebServer() {
  const char *headerKeys[] = {kUploadTokenHeader, kAdminPasswordHeader};
  g_server.collectHeaders(headerKeys, 2);

  g_server.on("/", HTTP_GET, handleRoot);
  g_server.on("/admin", HTTP_GET, handleRoot);
  g_server.on("/api/admin/auth", HTTP_GET, handleAdminAuthGet);
  g_server.on("/api/admin/auth", HTTP_POST, handleAdminAuthPost);
  g_server.on("/api/status", HTTP_GET, handleStatusApi);
  g_server.on("/api/image", HTTP_GET, handleCurrentImageGet);
  g_server.on("/api/config", HTTP_GET, handleConfigGet);
  g_server.on("/api/config", HTTP_POST, handleConfigUpdate);
  g_server.on("/api/security", HTTP_GET, handleSecurityGet);
  g_server.on("/api/security", HTTP_POST, handleSecurityUpdate);
  g_server.on("/api/users", HTTP_GET, handleUsersGet);
  g_server.on("/api/users", HTTP_POST, handleUsersUpdate);
  g_server.on("/api/tcp-sessions/disconnect", HTTP_POST, handleTcpSessionDisconnect);
  g_server.on("/api/logs", HTTP_GET, handleLogsGet);
  g_server.on("/api/logs/clear", HTTP_POST, handleLogsClear);
  g_server.on("/api/history", HTTP_GET, handleHistoryGet);
  g_server.on("/api/history/clear", HTTP_POST, handleHistoryClear);
  g_server.on("/api/clear", HTTP_POST, handleClearImage);
  g_server.on("/api/repaint", HTTP_POST, handleRepaint);
  g_server.on("/api/test-pattern", HTTP_POST, handleSelfTestPattern);
  g_server.on("/api/reboot", HTTP_POST, handleReboot);
  g_server.on("/api/upload", HTTP_POST, handleUploadRequestFinished, handleUploadData);
  g_server.on("/api/update", HTTP_POST, handleFirmwareUpdateFinished, handleFirmwareUpdateData);
  g_server.on("/favicon.ico", HTTP_GET, []() { g_server.send(204, "image/x-icon", ""); });
  g_server.onNotFound(handleNotFound);
  g_server.begin();
}

void ensureRuntimeSecrets() {
  if (g_runtimeAdminPassword.isEmpty()) {
    g_runtimeAdminPassword = randomAlphaNumeric(10);
  }
  if (g_apSsid.isEmpty()) {
    g_apSsid = String(kSetupApSsidPrefix) + randomAlphaNumeric(4);
  }
  if (g_apPassword.isEmpty()) {
    g_apPassword = randomDigits(8);
  }
}

void startProvisioningAccessPoint(const String &reason) {
  ensureRuntimeSecrets();
  g_apConfigReason = reason;
  WiFi.disconnect(true);
  delay(80);
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP(g_apSsid.c_str(), g_apPassword.c_str());
  g_apConfigMode = true;
  g_runtime.standbyActive = false;
  g_runtime.timeoutActive = false;
  g_runtime.standbyReferenceAtMs = millis();
  restoreActiveBacklight();
  setStatus(String("AP config mode: ") + g_apSsid);
  addLog("warn", String("ap config mode enabled: ssid=") + g_apSsid + " reason=" + reason);
  drawProvisioningScreen();
}

void stopProvisioningAccessPoint() {
  if (!g_apConfigMode) {
    return;
  }
  WiFi.softAPdisconnect(true);
  g_apConfigMode = false;
  g_apConfigReason = "";
  g_runtime.standbyReferenceAtMs = millis();
  restoreActiveBacklight();
  addLog("info", "ap config mode disabled");
}

void connectWiFi() {
  ensureRuntimeSecrets();
  WiFi.setAutoReconnect(g_settings.wifiAutoReconnect);
  g_lastWifiAttemptMs = millis();

  if (!hasWifiCredentials()) {
    startProvisioningAccessPoint("wifi not configured");
    return;
  }

  WiFi.disconnect(true);
  delay(80);
  WiFi.mode(g_apConfigMode ? WIFI_AP_STA : WIFI_STA);
  WiFi.setHostname(g_settings.wifiHostname.c_str());
  WiFi.begin(g_settings.wifiSsid.c_str(), g_settings.wifiPassword.c_str());
  esp_wifi_set_ps(g_settings.wifiPowerSave ? WIFI_PS_MIN_MODEM : WIFI_PS_NONE);
  esp_wifi_set_max_tx_power(g_settings.wifiTxPowerQuarterDbm);

  setStatus(F("Connecting Wi-Fi"));
  drawBootScreen();

  const unsigned long deadline = millis() + 20000UL;
  while (WiFi.status() != WL_CONNECTED && millis() < deadline) {
    delay(250);
  }

  if (WiFi.status() == WL_CONNECTED) {
    stopProvisioningAccessPoint();
    setStatus(String("Wi-Fi connected: ") + WiFi.localIP().toString());
    addLog("info", String("Wi-Fi connected: ") + WiFi.localIP().toString());
  } else {
    startProvisioningAccessPoint("wifi connect timeout");
  }
}

void initDisplay() {
  pinMode(kBacklightPin, OUTPUT);
  digitalWrite(kBacklightPin, HIGH);
  g_backlightPwmReady = false;
#if defined(ARDUINO_ARCH_ESP32)
  if (ledcAttach(kBacklightPin, kBacklightPwmFreqHz, kBacklightPwmResolutionBits)) {
    g_backlightPwmReady = true;
  }
#endif
  restoreActiveBacklight();

  if (!g_display->begin()) {
    Serial.println(F("Display init failed"));
    return;
  }

  g_displayReady = true;
  g_display->fillScreen(BLACK);
  g_display->setTextColor(WHITE);
}

void initStorage() {
  g_storageReady = LittleFS.begin(false);
  if (!g_storageReady) {
    addLog("warn", "LittleFS mount failed; config persistence disabled");
  } else {
    addLog("info", "LittleFS mounted");
  }
}

void restoreSavedImageState() {
  g_runtime.imageRestoredAtBoot = false;
  if (g_uploadBreadcrumb.magic != kUploadBreadcrumbMagic || g_uploadBreadcrumb.active == 0U) {
    return;
  }

  const String stage = uploadBreadcrumbStageLabel(static_cast<UploadBreadcrumbStage>(g_uploadBreadcrumb.stage));
  const String fileName = String(g_uploadBreadcrumb.fileName);
  const String detail = String(g_uploadBreadcrumb.detail);
  String hint = String("stage=") + stage + ", bytes=" + String(g_uploadBreadcrumb.bytes);
  if (!detail.isEmpty()) {
    hint += ", ";
    hint += detail;
  }
  if (!fileName.isEmpty()) {
    hint += ", file=";
    hint += fileName;
  }

  g_runtime.lastError = "previous upload interrupted";
  g_runtime.lastHint = hint;
  addLog("warn", String("upload breadcrumb recovered: ") + hint);
  addHistory("failed", fileName.isEmpty() ? String("unknown.jpg") : fileName, g_uploadBreadcrumb.bytes, 0, 0,
             String("interrupted at ") + stage);
  drawErrorScreen("previous upload interrupted", hint);
  clearUploadBreadcrumb();
}

}  // namespace

void setup() {
  Serial.begin(115200);
  delay(500);
  clearLogs();
  addLog("info", "boot sequence started");

  initDisplay();
  g_runtime.standbyReferenceAtMs = millis();
  initStorage();
  loadSettings();
  loadSecuritySettings();
  ensureRuntimeSecrets();
  drawSelfTestPattern("dashboard");
  delay(900);
  drawBootScreen();
  connectWiFi();
  restoreSavedImageState();
  setupWebServer();
  restartTcpStreamServer();
  if (!(g_runtime.screenMode == ScreenMode::Error && !currentImageExists())) {
    refreshDisplayState(true);
  }
}

void loop() {
  g_server.handleClient();
  handleTcpStreamServer();

  if (g_pendingWifiReconnect) {
    g_pendingWifiReconnect = false;
    connectWiFi();
    restartTcpStreamServer();
    refreshDisplayState(true);
  }

  if (!g_apConfigMode && g_settings.wifiAutoReconnect && WiFi.status() != WL_CONNECTED &&
      (millis() - g_lastWifiAttemptMs) > kWifiRetryIntervalMs) {
    connectWiFi();
    restartTcpStreamServer();
    refreshDisplayState(true);
  }

  const bool imagePresent = currentImageExists();
  const bool timedOut = isImageTimedOut();
  const bool standbyDue = isImageStandbyDue();
  const ScreenMode targetMode =
      g_apConfigMode ? ScreenMode::Provisioning
                     : (standbyDue ? ScreenMode::Standby
                 : (imagePresent ? (timedOut ? ScreenMode::TimedOut : ScreenMode::ShowingImage)
                                 : ScreenMode::WaitingImage));
  if (timedOut != g_runtime.timeoutActive || standbyDue != g_runtime.standbyActive) {
    refreshDisplayState(true);
  } else if (timedOut && !standbyDue && ((millis() - g_runtime.lastTimedScreenRefreshMs) >= kTimedOutRefreshMs)) {
    refreshDisplayState(true);
  } else if (g_runtime.screenMode != targetMode && g_runtime.screenMode != ScreenMode::Error &&
             g_runtime.screenMode != ScreenMode::UpdatingFirmware && g_runtime.screenMode != ScreenMode::SelfTest) {
    refreshDisplayState(true);
  }

  if (g_pendingRestartAtMs != 0 && millis() >= g_pendingRestartAtMs) {
    ESP.restart();
  }

  delay(2);
}
