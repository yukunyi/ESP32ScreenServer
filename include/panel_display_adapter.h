#pragma once

#include <Adafruit_GFX.h>
#include <Arduino.h>
#include <esp_display_panel.hpp>
#include <freertos/semphr.h>

class PanelDisplayAdapter : public Adafruit_GFX {
 public:
  PanelDisplayAdapter(uint16_t width, uint16_t height);
  ~PanelDisplayAdapter() override;

  bool begin();
  void flush(bool waitForVsync);
  uint16_t *getFramebuffer();
  uint16_t color565(uint8_t red, uint8_t green, uint8_t blue) const;
  void draw16bitRGBBitmap(int16_t x, int16_t y, const uint16_t *bitmap, int16_t width, int16_t height);

  void drawPixel(int16_t x, int16_t y, uint16_t color) override;
  void fillScreen(uint16_t color) override;
  void drawFastVLine(int16_t x, int16_t y, int16_t height, uint16_t color) override;
  void drawFastHLine(int16_t x, int16_t y, int16_t width, uint16_t color) override;
  void fillRect(int16_t x, int16_t y, int16_t width, int16_t height, uint16_t color) override;

 private:
  static constexpr uint8_t kFrameBufferCount = 2;
  static constexpr uint32_t kSwapTimeoutMs = 120;

  static bool IRAM_ATTR onRefreshFinish(void *userData);

  bool waitForRefresh(uint32_t timeoutMs);
  bool copyActiveFrameToDrawFrame();
  void clearFrameBuffers(uint16_t color);
  uint16_t *drawBuffer();
  const uint16_t *activeBuffer() const;
  size_t frameBytes() const;

  esp_panel::board::Board *board_ = nullptr;
  esp_panel::drivers::LCD *lcd_ = nullptr;
  uint16_t *frameBuffers_[kFrameBufferCount] = {nullptr, nullptr};
  uint8_t activeBufferIndex_ = 0;
  uint8_t drawBufferIndex_ = 0;
  SemaphoreHandle_t refreshSemaphore_ = nullptr;
  bool ready_ = false;
};
