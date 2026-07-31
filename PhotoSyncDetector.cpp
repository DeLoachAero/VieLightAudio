#include "PhotoSyncDetector.h"

PhotoSyncDetector* PhotoSyncDetector::isrOwner_ = nullptr;

PhotoSyncDetector::PhotoSyncDetector() = default;

bool PhotoSyncDetector::begin(const Config& config) {
  if (isrOwner_ != nullptr && isrOwner_ != this) {
    return false;
  }

  config_ = config;
  pinMode(config_.inputPin, INPUT);

  isrOwner_ = this;
  running_ = true;
  reset();
  attachInterrupt(digitalPinToInterrupt(config_.inputPin), interruptRouter,
                  CHANGE);
  return true;
}

void PhotoSyncDetector::end() {
  if (!running_) {
    return;
  }

  detachInterrupt(digitalPinToInterrupt(config_.inputPin));
  running_ = false;
  if (isrOwner_ == this) {
    isrOwner_ = nullptr;
  }
}

void PhotoSyncDetector::reset() {
  const bool active =
      (digitalRead(config_.inputPin) == (config_.activeLow ? LOW : HIGH));

  noInterrupts();
  isrInputActive_ = active;
  isrEdgeNumber_ = 0;
  isrRejectedActiveEdges_ = 0;
  isrLastActiveEdgeUs_ = 0;
  isrRawPeriodUs_ = 0;
  isrPulseStartUs_ = 0;
  isrActiveWidthUs_ = 0;
  interrupts();

  snapshot_ = Snapshot();
  snapshot_.inputActive = active;
  processedEdgeNumber_ = 0;
  previousEdgeUs_ = 0;
}

void PhotoSyncDetector::interruptRouter() {
  if (isrOwner_ != nullptr) {
    isrOwner_->handleInterrupt();
  }
}

void PhotoSyncDetector::handleInterrupt() {
  const uint32_t nowUs = micros();
  const bool active =
      (digitalRead(config_.inputPin) == (config_.activeLow ? LOW : HIGH));
  isrInputActive_ = active;

  if (active) {
    const uint32_t previousUs = isrLastActiveEdgeUs_;
    const uint32_t periodUs = nowUs - previousUs;

    if (previousUs != 0 && periodUs < config_.glitchRejectUs) {
      isrRejectedActiveEdges_ = isrRejectedActiveEdges_ + 1;
      return;
    }

    isrRawPeriodUs_ = (previousUs == 0) ? 0 : periodUs;
    isrLastActiveEdgeUs_ = nowUs;
    isrPulseStartUs_ = nowUs;
    isrEdgeNumber_ = isrEdgeNumber_ + 1;
    return;
  }

  if (isrPulseStartUs_ != 0) {
    isrActiveWidthUs_ = nowUs - isrPulseStartUs_;
  }
}

bool PhotoSyncDetector::update() {
  bool inputActive;
  uint32_t edgeNumber;
  uint32_t rejectedActiveEdges;
  uint32_t lastActiveEdgeUs;
  uint32_t rawPeriodUs;
  uint32_t activeWidthUs;

  noInterrupts();
  inputActive = isrInputActive_;
  edgeNumber = isrEdgeNumber_;
  rejectedActiveEdges = isrRejectedActiveEdges_;
  lastActiveEdgeUs = isrLastActiveEdgeUs_;
  rawPeriodUs = isrRawPeriodUs_;
  activeWidthUs = isrActiveWidthUs_;
  interrupts();

  // Read "now" after the ISR snapshot. If an edge arrived between an earlier
  // micros() call and the snapshot, unsigned age subtraction would underflow
  // and falsely look like a multi-second no-signal timeout.
  const uint32_t nowUs = micros();

  snapshot_.inputActive = inputActive;
  snapshot_.edgeNumber = edgeNumber;
  snapshot_.rejectedActiveEdges = rejectedActiveEdges;
  snapshot_.lastActiveEdgeUs = lastActiveEdgeUs;
  snapshot_.ageUs =
      (lastActiveEdgeUs == 0) ? UINT32_MAX : nowUs - lastActiveEdgeUs;

  const bool newEdge = edgeNumber != processedEdgeNumber_;
  if (newEdge) {
    processedEdgeNumber_ = edgeNumber;
    snapshot_.rawPeriodUs = rawPeriodUs;
    snapshot_.activeWidthUs = activeWidthUs;
    snapshot_.periodInRange =
        rawPeriodUs >= config_.minPeriodUs &&
        rawPeriodUs <= config_.maxPeriodUs;

    if (previousEdgeUs_ != 0 && snapshot_.filteredPeriodUs != 0) {
      const uint32_t expectedUs =
          previousEdgeUs_ + snapshot_.filteredPeriodUs;
      snapshot_.phaseErrorUs =
          static_cast<int32_t>(lastActiveEdgeUs - expectedUs);
    } else {
      snapshot_.phaseErrorUs = 0;
    }
    previousEdgeUs_ = lastActiveEdgeUs;

    if (rawPeriodUs == 0) {
      snapshot_.state = LockState::Acquiring;
    } else if (snapshot_.periodInRange) {
      snapshot_.badPeriods = 0;
      if (snapshot_.goodPeriods < UINT8_MAX) {
        ++snapshot_.goodPeriods;
      }

      if (snapshot_.filteredPeriodUs == 0) {
        snapshot_.filteredPeriodUs = rawPeriodUs;
      } else {
        // 1/8 IIR smoothing. The phase-error field retains instantaneous
        // timing error while the period estimate rejects edge jitter.
        const int32_t difference =
            static_cast<int32_t>(rawPeriodUs - snapshot_.filteredPeriodUs);
        snapshot_.filteredPeriodUs += difference / 8;
      }

      if (snapshot_.goodPeriods >= config_.goodPeriodsToLock) {
        snapshot_.state = LockState::Locked;
      } else if (snapshot_.state != LockState::Locked) {
        snapshot_.state = LockState::Acquiring;
      }
    } else {
      snapshot_.goodPeriods = 0;
      ++snapshot_.invalidPeriodCount;
      snapshot_.lastInvalidPeriodUs = rawPeriodUs;
      if (snapshot_.badPeriods < UINT8_MAX) {
        ++snapshot_.badPeriods;
      }

      if (snapshot_.state == LockState::Locked &&
          snapshot_.badPeriods >= config_.badPeriodsToUnlock) {
        snapshot_.state = LockState::Acquiring;
      } else if (snapshot_.state == LockState::NoSignal) {
        snapshot_.state = LockState::Acquiring;
      }
    }
  }

  if (lastActiveEdgeUs == 0 ||
      snapshot_.ageUs > config_.noSignalTimeoutUs) {
    snapshot_.state = LockState::NoSignal;
    snapshot_.goodPeriods = 0;
    snapshot_.badPeriods = 0;
    snapshot_.periodInRange = false;
    snapshot_.phase = 0.0f;
  }

  if (snapshot_.filteredPeriodUs != 0) {
    snapshot_.frequencyHz =
        1000000.0f / static_cast<float>(snapshot_.filteredPeriodUs);
    snapshot_.dutyPercent =
        100.0f * static_cast<float>(snapshot_.activeWidthUs) /
        static_cast<float>(snapshot_.filteredPeriodUs);
    snapshot_.predictedNextEdgeUs =
        snapshot_.lastActiveEdgeUs + snapshot_.filteredPeriodUs;

    if (snapshot_.state == LockState::Locked) {
      const uint32_t elapsedUs = nowUs - snapshot_.lastActiveEdgeUs;
      snapshot_.phase =
          static_cast<float>(elapsedUs % snapshot_.filteredPeriodUs) /
          static_cast<float>(snapshot_.filteredPeriodUs);
    }
  } else {
    snapshot_.frequencyHz = 0.0f;
    snapshot_.dutyPercent = 0.0f;
    snapshot_.predictedNextEdgeUs = 0;
    snapshot_.phase = 0.0f;
  }

  return newEdge;
}

const PhotoSyncDetector::Snapshot& PhotoSyncDetector::snapshot() const {
  return snapshot_;
}

bool PhotoSyncDetector::isLocked() const {
  return snapshot_.state == LockState::Locked;
}

uint32_t PhotoSyncDetector::predictedNextEdgeUs() const {
  return snapshot_.predictedNextEdgeUs;
}

const char* PhotoSyncDetector::stateName(LockState state) {
  switch (state) {
    case LockState::NoSignal:
      return "NO_SIGNAL";
    case LockState::Acquiring:
      return "ACQUIRING";
    case LockState::Locked:
      return "LOCKED";
  }
  return "UNKNOWN";
}
