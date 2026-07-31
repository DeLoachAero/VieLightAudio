#pragma once

#include <Arduino.h>

#include "LowLatencyAudioHardware.h"

// Owns the codec, continuous I2S stream, carrier oscillator, and one-shot
// audio gate. A light-on event requests exactly 12.5 ms of live carrier while
// oscillator phase and the 48 kHz stream continue through silent intervals.
class VieLightAudioOutput {
 public:
  static constexpr uint32_t kSampleRate = 48000;
  static constexpr uint16_t kLiveFrames = 600;  // 12.5 ms at 48 kHz
  static constexpr uint16_t kBlockFrames = 64;  // 256 bytes, 1.33 ms stereo
  static constexpr uint8_t kDmaDescriptorCount =
      LowLatencyAudioHardware::kDmaDescriptorCount;
  static constexpr uint16_t kDmaFramesPerDescriptor =
      LowLatencyAudioHardware::kDmaFramesPerDescriptor;

  bool begin(uint16_t carrierHz, uint8_t volume);

  void setCarrierHz(uint16_t carrierHz);
  void setVolume(uint8_t volume);

  // ISR-safe, although the application calls it only after detector lock and
  // period qualification in loop().
  void IRAM_ATTR triggerPulse();
  void cancelPulse();

  // Continuously writes one carrier-or-silence block to I2S.
  bool service();

  // Used after the real session is known to have ended.
  void playCompletionSequence();

 private:
  static constexpr uint8_t kChannels = 2;
  static constexpr uint16_t kRampFrames = 48;  // 1 ms
  static constexpr int16_t kAmplitude = 5000;

  bool write(const int16_t* samples, size_t bytes);
  int16_t nextSample();

  LowLatencyAudioHardware hardware_;

  volatile uint32_t requestedPulseSequence_ = 0;
  uint32_t handledPulseSequence_ = 0;
  uint16_t liveFramesRemaining_ = 0;

  uint16_t carrierHz_ = 150;
  uint8_t volume_ = 70;
  float phase_ = 0.0f;
  bool initialized_ = false;

  int16_t block_[kBlockFrames * kChannels] = {};
};