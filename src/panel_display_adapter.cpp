#include "panel_display_adapter.h"

#include <cstring>

#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

using namespace esp_panel::board;
using namespace esp_panel::drivers;

namespace {

constexpr uint32_t kBounceBufferPixels = 800U * 20U;

}

PanelDisplayAdapter::PanelDisplayAdapter(uint16_t width, uint16_t height) : Adafruit_GFX(width, height) {}

PanelDisplayAdapter::~PanelDisplayAdapter() {
  if (refreshSemaphore_ != nullptr) {
    vSemaphoreDelete(refreshSemaphore_);
    refreshSemaphore_ = nullptr;
  }
  delete board_;
  board_ = nullptr;
  lcd_ = nullptr;
}

bool PanelDisplayAdapter::begin() {
  if (ready_) {
    return true;
  }

  board_ = new Board();
  if (board_ == nullptr) {
    return false;
  }

  if (!board_->init()) {
    return false;
  }

  lcd_ = board_->getLCD();
  if (lcd_ == nullptr) {
    return false;
  }

  lcd_->configFrameBufferNumber(kFrameBufferCount);
  auto *bus = lcd_->getBus();
  if (bus != nullptr && bus->getBasicAttributes().type == ESP_PANEL_BUS_TYPE_RGB) {
    static_cast<BusRGB *>(bus)->configRGB_BounceBufferSize(kBounceBufferPixels);
  }

  if (!board_->begin()) {
    return false;
  }

  for (uint8_t index = 0; index < kFrameBufferCount; ++index) {
    frameBuffers_[index] = static_cast<uint16_t *>(lcd_->getFrameBufferByIndex(index));
    if (frameBuffers_[index] == nullptr) {
      return false;
    }
  }

  refreshSemaphore_ = xSemaphoreCreateBinary();
  if (refreshSemaphore_ == nullptr) {
    return false;
  }

  lcd_->attachRefreshFinishCallback(onRefreshFinish, this);

  activeBufferIndex_ = 0;
  drawBufferIndex_ = 1;
  clearFrameBuffers(0x0000);
  lcd_->switchFrameBufferTo(frameBuffers_[activeBufferIndex_]);
  copyActiveFrameToDrawFrame();
  ready_ = true;

  return true;
}

void PanelDisplayAdapter::flush(bool waitForVsync) {
  if (!ready_ || lcd_ == nullptr) {
    return;
  }

  if (refreshSemaphore_ != nullptr) {
    xSemaphoreTake(refreshSemaphore_, 0);
  }

  if (!lcd_->switchFrameBufferTo(frameBuffers_[drawBufferIndex_])) {
    return;
  }

  if (waitForVsync) {
    waitForRefresh(kSwapTimeoutMs);
  }

  const uint8_t previousActiveIndex = activeBufferIndex_;
  activeBufferIndex_ = drawBufferIndex_;
  drawBufferIndex_ = previousActiveIndex;
  copyActiveFrameToDrawFrame();
}

uint16_t *PanelDisplayAdapter::getFramebuffer() {
  return drawBuffer();
}

uint16_t PanelDisplayAdapter::color565(uint8_t red, uint8_t green, uint8_t blue) const {
  return static_cast<uint16_t>(((red & 0xF8U) << 8) | ((green & 0xFCU) << 3) | (blue >> 3));
}

void PanelDisplayAdapter::draw16bitRGBBitmap(int16_t x, int16_t y, const uint16_t *bitmap, int16_t bitmapWidth,
                                             int16_t bitmapHeight) {
  if (!ready_ || bitmap == nullptr || bitmapWidth <= 0 || bitmapHeight <= 0) {
    return;
  }

  int16_t srcX = 0;
  int16_t srcY = 0;
  int16_t copyWidth = bitmapWidth;
  int16_t copyHeight = bitmapHeight;

  if (x < 0) {
    srcX = -x;
    copyWidth += x;
    x = 0;
  }
  if (y < 0) {
    srcY = -y;
    copyHeight += y;
    y = 0;
  }
  if (x >= this->width() || y >= this->height() || copyWidth <= 0 || copyHeight <= 0) {
    return;
  }
  if ((x + copyWidth) > this->width()) {
    copyWidth = this->width() - x;
  }
  if ((y + copyHeight) > this->height()) {
    copyHeight = this->height() - y;
  }
  if (copyWidth <= 0 || copyHeight <= 0) {
    return;
  }

  uint16_t *target = drawBuffer();
  if (target == nullptr) {
    return;
  }

  for (int16_t row = 0; row < copyHeight; ++row) {
    const uint16_t *sourceRow = bitmap + static_cast<size_t>(srcY + row) * static_cast<size_t>(bitmapWidth) + srcX;
    uint16_t *targetRow = target + static_cast<size_t>(y + row) * static_cast<size_t>(this->width()) + x;
    memcpy(targetRow, sourceRow, static_cast<size_t>(copyWidth) * sizeof(uint16_t));
  }
}

void PanelDisplayAdapter::drawPixel(int16_t x, int16_t y, uint16_t color) {
  if (!ready_ || x < 0 || y < 0 || x >= this->width() || y >= this->height()) {
    return;
  }

  uint16_t *target = drawBuffer();
  if (target == nullptr) {
    return;
  }

  target[static_cast<size_t>(y) * static_cast<size_t>(this->width()) + static_cast<size_t>(x)] = color;
}

void PanelDisplayAdapter::fillScreen(uint16_t color) {
  fillRect(0, 0, this->width(), this->height(), color);
}

void PanelDisplayAdapter::drawFastVLine(int16_t x, int16_t y, int16_t lineHeight, uint16_t color) {
  fillRect(x, y, 1, lineHeight, color);
}

void PanelDisplayAdapter::drawFastHLine(int16_t x, int16_t y, int16_t lineWidth, uint16_t color) {
  fillRect(x, y, lineWidth, 1, color);
}

void PanelDisplayAdapter::fillRect(int16_t x, int16_t y, int16_t rectWidth, int16_t rectHeight, uint16_t color) {
  if (!ready_ || rectWidth <= 0 || rectHeight <= 0) {
    return;
  }

  if (x < 0) {
    rectWidth += x;
    x = 0;
  }
  if (y < 0) {
    rectHeight += y;
    y = 0;
  }
  if (x >= this->width() || y >= this->height() || rectWidth <= 0 || rectHeight <= 0) {
    return;
  }
  if ((x + rectWidth) > this->width()) {
    rectWidth = this->width() - x;
  }
  if ((y + rectHeight) > this->height()) {
    rectHeight = this->height() - y;
  }
  if (rectWidth <= 0 || rectHeight <= 0) {
    return;
  }

  uint16_t *target = drawBuffer();
  if (target == nullptr) {
    return;
  }

  for (int16_t row = 0; row < rectHeight; ++row) {
    uint16_t *targetRow = target + static_cast<size_t>(y + row) * static_cast<size_t>(this->width()) + x;
    for (int16_t column = 0; column < rectWidth; ++column) {
      targetRow[column] = color;
    }
  }
}

bool IRAM_ATTR PanelDisplayAdapter::onRefreshFinish(void *userData) {
  auto *self = static_cast<PanelDisplayAdapter *>(userData);
  if (self == nullptr || self->refreshSemaphore_ == nullptr) {
    return false;
  }

  BaseType_t highTaskWoken = pdFALSE;
  xSemaphoreGiveFromISR(self->refreshSemaphore_, &highTaskWoken);
  return highTaskWoken == pdTRUE;
}

bool PanelDisplayAdapter::waitForRefresh(uint32_t timeoutMs) {
  if (refreshSemaphore_ == nullptr) {
    return false;
  }
  return xSemaphoreTake(refreshSemaphore_, pdMS_TO_TICKS(timeoutMs)) == pdTRUE;
}

bool PanelDisplayAdapter::copyActiveFrameToDrawFrame() {
  uint16_t *target = drawBuffer();
  const uint16_t *source = activeBuffer();
  if (target == nullptr || source == nullptr) {
    return false;
  }
  memcpy(target, source, frameBytes());
  return true;
}

void PanelDisplayAdapter::clearFrameBuffers(uint16_t color) {
  for (uint8_t index = 0; index < kFrameBufferCount; ++index) {
    if (frameBuffers_[index] == nullptr) {
      continue;
    }
    uint16_t *cursor = frameBuffers_[index];
    const size_t pixels = static_cast<size_t>(this->width()) * static_cast<size_t>(this->height());
    for (size_t pixel = 0; pixel < pixels; ++pixel) {
      cursor[pixel] = color;
    }
  }
}

uint16_t *PanelDisplayAdapter::drawBuffer() {
  return frameBuffers_[drawBufferIndex_];
}

const uint16_t *PanelDisplayAdapter::activeBuffer() const {
  return frameBuffers_[activeBufferIndex_];
}

size_t PanelDisplayAdapter::frameBytes() const {
  return static_cast<size_t>(this->width()) * static_cast<size_t>(this->height()) * sizeof(uint16_t);
}
