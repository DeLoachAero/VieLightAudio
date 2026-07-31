#pragma once

#include <Arduino.h>
#include <Adafruit_NeoPixel.h>

// Owns the Atom Matrix LEDs and all VieLightAudio presentation choices.
//
// The application supplies a small view model. This class deliberately knows
// nothing about the audio codec, Preferences, session timing, or the
// photoreceptor implementation.
class AtomMatrixAudioUi {
 public:
  enum class Status : uint8_t {
    NoPulse,
    Acquiring,
    Locked,
    Error,
  };

  struct Model {
    uint8_t volumeIndex = 0;
    uint8_t volumeCount = 5;
    uint8_t carrierIndex = 0;
    Status status = Status::NoPulse;
  };

  AtomMatrixAudioUi();

  void begin(uint8_t brightness = 40);

  // Repaints only when the visible model has changed.
  void render(const Model& model);

  // Marks the current model for repaint after an external display event.
  void invalidate();

  // Shows the dedicated red-X fatal initialization pattern.
  void showAudioInitFailure();

 private:
  static constexpr uint8_t kDataPin = 27;
  static constexpr uint8_t kWidth = 5;
  static constexpr uint8_t kHeight = 5;
  static constexpr uint8_t kLedCount = kWidth * kHeight;

  static uint8_t xyToIndex(uint8_t x, uint8_t y);
  static bool modelsEqual(const Model& left, const Model& right);

  void paint(const Model& model);
  void paintError();

  Adafruit_NeoPixel pixels_;
  Model displayedModel_;
  bool begun_ = false;
  bool dirty_ = true;
  bool hasDisplayedModel_ = false;
};
