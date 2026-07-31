#pragma once

#include <Arduino.h>
#include <Wire.h>
#include <driver/i2s_std.h>

#include "es8311.h"

// Minimal Atomic Audio 3.5 Base hardware layer with a deliberately shallow
// transmit-only DMA queue. Codec and amplifier setup mirrors M5EchoBase, but
// I2S buffering is owned by this project so physical latency is bounded.
class LowLatencyAudioHardware {
 public:
  static constexpr uint8_t kDmaDescriptorCount = 4;
  static constexpr uint16_t kDmaFramesPerDescriptor = 64;

  bool begin(uint32_t sampleRate,
             int i2cSda,
             int i2cScl,
             int i2sWs,
             int i2sDout,
             int i2sBck,
             uint8_t volume,
             TwoWire& wire);

  bool setVolume(uint8_t volume);
  bool setMute(bool mute);
  bool write(const int16_t* samples, size_t bytes);

 private:
  bool beginI2s(uint32_t sampleRate, int ws, int dout, int bck);
  bool beginCodec(uint32_t sampleRate);
  bool beginIoExpander();
  bool writeRegister(uint8_t address, uint8_t reg, uint8_t value);

  TwoWire* wire_ = nullptr;
  es8311_handle_t codec_ = nullptr;
  i2s_chan_handle_t txChannel_ = nullptr;
  bool initialized_ = false;
};