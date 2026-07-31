#pragma once

#include <Arduino.h>

// Edge-timed 40 Hz detector with a small digital phase/period tracker.
//
// This class deliberately has no M5Stack or LED dependencies. Copy this file
// and PhotoSyncDetector.cpp into VieLightAudio when the POC is complete.
class PhotoSyncDetector {
 public:
  enum class LockState : uint8_t {
    NoSignal,
    Acquiring,
    Locked,
  };

  struct Config {
    uint8_t inputPin = 26;
    bool activeLow = true;

    // 40 Hz nominal, with a generous 35.7-45.5 Hz acquisition window.
    uint32_t minPeriodUs = 22000;
    uint32_t maxPeriodUs = 28000;

    // Reject any active edge inside the earliest valid target period. This
    // suppresses threshold chatter at the opposite edge of a 50% waveform.
    uint32_t glitchRejectUs = 22000;

    // Eight good periods acquires lock; six bad periods release it.
    uint8_t goodPeriodsToLock = 8;
    uint8_t badPeriodsToUnlock = 6;

    // Four or more missing 40 Hz periods means that the signal is gone.
    uint32_t noSignalTimeoutUs = 125000;
  };

  struct Snapshot {
    LockState state = LockState::NoSignal;
    bool inputActive = false;
    bool periodInRange = false;

    uint32_t edgeNumber = 0;
    uint32_t rejectedActiveEdges = 0;
    uint32_t lastActiveEdgeUs = 0;
    uint32_t predictedNextEdgeUs = 0;
    uint32_t ageUs = 0;

    uint32_t rawPeriodUs = 0;
    uint32_t filteredPeriodUs = 0;
    uint32_t activeWidthUs = 0;
    uint32_t invalidPeriodCount = 0;
    uint32_t lastInvalidPeriodUs = 0;
    int32_t phaseErrorUs = 0;

    uint8_t goodPeriods = 0;
    uint8_t badPeriods = 0;

    float frequencyHz = 0.0f;
    float dutyPercent = 0.0f;
    float phase = 0.0f;
  };

  PhotoSyncDetector();

  // Returns false only if another PhotoSyncDetector already owns the ISR.
  bool begin(const Config& config);
  void end();
  void reset();

  // Call frequently from loop(). Returns true once for every accepted
  // light-active edge, including acquisition edges.
  bool update();

  const Snapshot& snapshot() const;
  bool isLocked() const;
  uint32_t predictedNextEdgeUs() const;

  static const char* stateName(LockState state);

 private:
  static PhotoSyncDetector* isrOwner_;
  static void IRAM_ATTR interruptRouter();
  void IRAM_ATTR handleInterrupt();

  Config config_;
  Snapshot snapshot_;
  bool running_ = false;

  volatile bool isrInputActive_ = false;
  volatile uint32_t isrEdgeNumber_ = 0;
  volatile uint32_t isrRejectedActiveEdges_ = 0;
  volatile uint32_t isrLastActiveEdgeUs_ = 0;
  volatile uint32_t isrRawPeriodUs_ = 0;
  volatile uint32_t isrPulseStartUs_ = 0;
  volatile uint32_t isrActiveWidthUs_ = 0;

  uint32_t processedEdgeNumber_ = 0;
  uint32_t previousEdgeUs_ = 0;
};
