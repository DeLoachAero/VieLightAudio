/*
  VieLightAudio - photoreceptor-synchronized audio gate

  Hardware:
    M5Stack Atom Matrix on an Atomic Audio 3.5 Base

  Behavior:
    - The Grove photoreceptor input is qualified as a 40 Hz waveform.
    - Every qualified light-on edge starts 600 live audio frames (12.5 ms).
    - I2S continues at 48 kHz and writes zeros between live windows.
    - The carrier oscillator phase advances continuously while silent.
    - The timer starts on first lock; after 20 minutes, light-off ends the session.

  Grove connector:
    Black  = GND
    Red    = 5 V
    Yellow = GPIO26 (photoreceptor signal, active LOW)
    White  = GPIO32 (unused)

  Controls:
    Single click: switch between 150 Hz and 200 Hz
    Double click: select the next of five volume levels
    Hold 2 seconds: restart the 20-minute session

  Matrix:
    Left column: volume (1-5)
    Top right: 150 Hz selected
    Bottom right: 200 Hz selected
    Center bar: green = pulse present and locked, amber = acquiring,
                red = pulse absent
*/

#include <Arduino.h>
#include <M5Unified.h>
#include <Preferences.h>

#include "AtomMatrixAudioUi.h"
#include "PhotoSyncDetector.h"
#include "VieLightAudioOutput.h"

Preferences preferences;
bool preferencesReady = false;

AtomMatrixAudioUi matrixUi;
PhotoSyncDetector photoSync;
VieLightAudioOutput audioOutput;

static constexpr uint8_t PHOTO_PIN = 26;
static constexpr uint8_t GOOD_PERIODS_TO_LOCK = 8;
static constexpr uint32_t MINIMUM_SESSION_MS = 20UL * 60UL * 1000UL;
static constexpr uint32_t SERIAL_REPORT_INTERVAL_MS = 1000;
static constexpr uint32_t AUDIO_PIPELINE_LEAD_US = 6000;

static const uint16_t CARRIER_OPTIONS[] = {150, 200};
static constexpr uint8_t NUM_CARRIERS =
    sizeof(CARRIER_OPTIONS) / sizeof(CARRIER_OPTIONS[0]);

/*
  The ES8311's nominal 0-100 control spans a very wide attenuation range,
  so evenly spaced low values are effectively inaudible with our deliberately
  headroom-limited PCM waveform. Keep the five user choices in its useful
  listening range instead.
*/
static const uint8_t VOLUME_OPTIONS[] = {60, 65, 70, 75, 80};
static constexpr uint8_t NUM_VOLUMES =
    sizeof(VOLUME_OPTIONS) / sizeof(VOLUME_OPTIONS[0]);

enum class SyncState {
  NO_PULSE,
  ACQUIRING,
  LOCKED
};

uint8_t carrierIndex = 0;
uint8_t volumeIndex = 2;
SyncState syncState = SyncState::NO_PULSE;
bool detectorStarted = false;
bool sessionActive = false;
bool sessionTimerStarted = false;
bool minimumSessionElapsed = false;
bool completionPlayed = false;
bool holdHandled = false;
uint32_t sessionStartedMs = 0;
uint32_t lastSerialReportMs = 0;
bool predictiveTriggerArmed = false;
uint32_t predictiveTriggerDueUs = 0;

AtomMatrixAudioUi::Status uiStatusFor(SyncState state) {
  switch (state) {
    case SyncState::ACQUIRING:
      return AtomMatrixAudioUi::Status::Acquiring;
    case SyncState::LOCKED:
      return AtomMatrixAudioUi::Status::Locked;
    default:
      return AtomMatrixAudioUi::Status::NoPulse;
  }
}

void renderUi() {
  AtomMatrixAudioUi::Model model;
  model.volumeIndex = volumeIndex;
  model.volumeCount = NUM_VOLUMES;
  model.carrierIndex = carrierIndex;
  model.status = uiStatusFor(syncState);
  matrixUi.render(model);
}

void loadSavedSettings() {
  preferencesReady = preferences.begin("vielight", false);
  if (!preferencesReady) {
    Serial.println("Could not open settings storage; using defaults");
    return;
  }

  const uint8_t savedCarrier = preferences.getUChar("carrier", carrierIndex);
  const uint8_t savedVolume = preferences.getUChar("volume", volumeIndex);

  if (savedCarrier < NUM_CARRIERS) {
    carrierIndex = savedCarrier;
  }
  if (savedVolume < NUM_VOLUMES) {
    volumeIndex = savedVolume;
  }
}

void saveCarrierSetting() {
  if (preferencesReady) {
    preferences.putUChar("carrier", carrierIndex);
  }
}

void saveVolumeSetting() {
  if (preferencesReady) {
    preferences.putUChar("volume", volumeIndex);
  }
}

const char* syncStateName(SyncState state) {
  switch (state) {
    case SyncState::ACQUIRING:
      return "ACQUIRING";
    case SyncState::LOCKED:
      return "LOCKED";
    default:
      return "NO_PULSE";
  }
}

SyncState syncStateFor(
    const PhotoSyncDetector::Snapshot& detectorStatus) {
  switch (detectorStatus.state) {
    case PhotoSyncDetector::LockState::Acquiring:
      return SyncState::ACQUIRING;
    case PhotoSyncDetector::LockState::Locked:
      return SyncState::LOCKED;
    default:
      return SyncState::NO_PULSE;
  }
}

const char* sessionStateName() {
  if (!sessionActive) {
    return "COMPLETE";
  }
  if (!sessionTimerStarted) {
    return "WAITING_FOR_LOCK";
  }
  if (minimumSessionElapsed) {
    return "WAITING_FOR_LIGHT_OFF";
  }
  return "RUNNING";
}

void printStatus(const PhotoSyncDetector::Snapshot& detectorStatus) {
  Serial.printf(
      "session=%s state=%s input=%s edges=%lu rejected=%lu "
      "frequency_hz=%.3f duty_pct=%.1f carrier=%u volume=%u/100\n",
      sessionStateName(),
      syncStateName(syncState),
      detectorStatus.inputActive ? "LIGHT_ON" : "LIGHT_OFF",
      static_cast<unsigned long>(detectorStatus.edgeNumber),
      static_cast<unsigned long>(detectorStatus.rejectedActiveEdges),
      detectorStatus.frequencyHz,
      detectorStatus.dutyPercent,
      CARRIER_OPTIONS[carrierIndex],
      VOLUME_OPTIONS[volumeIndex]);
}

void startSession() {
  audioOutput.cancelPulse();
  predictiveTriggerArmed = false;
  audioOutput.setCarrierHz(CARRIER_OPTIONS[carrierIndex]);
  audioOutput.setVolume(VOLUME_OPTIONS[volumeIndex]);
  photoSync.reset();

  sessionStartedMs = 0;
  lastSerialReportMs = millis();
  sessionActive = true;
  sessionTimerStarted = false;
  minimumSessionElapsed = false;
  completionPlayed = false;
  syncState = SyncState::NO_PULSE;

  printStatus(photoSync.snapshot());
  renderUi();
}

void nextCarrier() {
  carrierIndex = (carrierIndex + 1) % NUM_CARRIERS;
  saveCarrierSetting();
  audioOutput.setCarrierHz(CARRIER_OPTIONS[carrierIndex]);
  printStatus(photoSync.snapshot());
  renderUi();
}

void nextVolume() {
  volumeIndex = (volumeIndex + 1) % NUM_VOLUMES;
  saveVolumeSetting();
  audioOutput.setVolume(VOLUME_OPTIONS[volumeIndex]);
  printStatus(photoSync.snapshot());
  renderUi();
}

void updatePhotoreceptor() {
  const bool newActiveEdge = photoSync.update();
  const PhotoSyncDetector::Snapshot& detectorStatus = photoSync.snapshot();
  const uint32_t nowMs = millis();
  const SyncState previousSyncState = syncState;

  if (sessionActive) {
    syncState = syncStateFor(detectorStatus);

    // The treatment clock starts only after the first qualified 40 Hz lock,
    // never at MCU boot or manual restart.
    if (!sessionTimerStarted &&
        detectorStatus.state == PhotoSyncDetector::LockState::Locked) {
      sessionTimerStarted = true;
      sessionStartedMs = nowMs;
      Serial.println("event=SESSION_TIMER_STARTED_ON_FIRST_LOCK");
    }

    // Twenty minutes is a minimum. Continue synchronized audio until the
    // detector observes the VieLight signal actually turn off.
    if (sessionTimerStarted && !minimumSessionElapsed &&
        nowMs - sessionStartedMs >= MINIMUM_SESSION_MS) {
      minimumSessionElapsed = true;
      Serial.println("event=MINIMUM_SESSION_ELAPSED_WAITING_FOR_LIGHT_OFF");
      printStatus(detectorStatus);
    }

    if (minimumSessionElapsed &&
        detectorStatus.state == PhotoSyncDetector::LockState::NoSignal) {
      sessionActive = false;
      syncState = SyncState::NO_PULSE;
      predictiveTriggerArmed = false;
      audioOutput.cancelPulse();
      Serial.println("event=SESSION_COMPLETE_LIGHT_OFF");
      printStatus(detectorStatus);
      renderUi();

      if (!completionPlayed) {
        completionPlayed = true;
        audioOutput.playCompletionSequence();
      }
      return;
    }

    // Once locked, each qualified edge predicts and arms exactly one audio
    // packet for the following light-on edge. The measured output-pipeline
    // delay then places the physical envelope at that future edge.
    if (newActiveEdge &&
        detectorStatus.state == PhotoSyncDetector::LockState::Locked &&
        detectorStatus.periodInRange &&
        detectorStatus.predictedNextEdgeUs != 0 &&
        detectorStatus.filteredPeriodUs > AUDIO_PIPELINE_LEAD_US) {
      predictiveTriggerDueUs =
          detectorStatus.predictedNextEdgeUs - AUDIO_PIPELINE_LEAD_US;
      predictiveTriggerArmed = true;
    }

    // Signed subtraction makes the deadline comparison safe across micros()
    // rollover as long as the deadline is less than 2^31 us away.
    if (syncState == SyncState::LOCKED && predictiveTriggerArmed &&
        static_cast<int32_t>(micros() - predictiveTriggerDueUs) >= 0) {
      predictiveTriggerArmed = false;
      audioOutput.triggerPulse();
    }
  } else {
    syncState = SyncState::NO_PULSE;
    predictiveTriggerArmed = false;
  }

  if (syncState != SyncState::LOCKED) {
    predictiveTriggerArmed = false;
  }

  if (previousSyncState == SyncState::LOCKED &&
      syncState != SyncState::LOCKED) {
    audioOutput.cancelPulse();
  }

  if (syncState != previousSyncState) {
    printStatus(detectorStatus);
    renderUi();
  }

  if (nowMs - lastSerialReportMs >= SERIAL_REPORT_INTERVAL_MS) {
    lastSerialReportMs = nowMs;
    printStatus(detectorStatus);
  }
}

void setup() {
  Serial.begin(115200);
  delay(300);

  auto cfg = M5.config();
  M5.begin(cfg);
  matrixUi.begin();

  Serial.println("\nVieLightAudio photoreceptor-synchronized gate");
  Serial.println(
      "Photoreceptor: Grove GPIO26, active LOW, target 40 Hz");
  Serial.printf(
      "Audio one-shot: %u frames = %.3f ms | block: %u frames = %.3f ms\n",
      VieLightAudioOutput::kLiveFrames,
      1000.0f * VieLightAudioOutput::kLiveFrames /
          VieLightAudioOutput::kSampleRate,
      VieLightAudioOutput::kBlockFrames,
      1000.0f * VieLightAudioOutput::kBlockFrames /
          VieLightAudioOutput::kSampleRate);
  Serial.printf(
      "I2S DMA: %u descriptors x %u frames = %.3f ms total capacity\n",
      VieLightAudioOutput::kDmaDescriptorCount,
      VieLightAudioOutput::kDmaFramesPerDescriptor,
      1000.0f * VieLightAudioOutput::kDmaDescriptorCount *
          VieLightAudioOutput::kDmaFramesPerDescriptor /
          VieLightAudioOutput::kSampleRate);
  Serial.printf(
      "Predictive audio lead: %lu us (measured pipeline compensation)\n",
      static_cast<unsigned long>(AUDIO_PIPELINE_LEAD_US));

  loadSavedSettings();

  const bool audioInitialized =
      audioOutput.begin(CARRIER_OPTIONS[carrierIndex],
                        VOLUME_OPTIONS[volumeIndex]);
  if (!audioInitialized) {
    Serial.println("Audio initialization failed");
    matrixUi.showAudioInitFailure();
    while (true) {
      delay(1000);
    }
  }

  PhotoSyncDetector::Config detectorConfig;
  detectorConfig.inputPin = PHOTO_PIN;
  detectorConfig.activeLow = true;
  detectorConfig.minPeriodUs = 22000;
  detectorConfig.maxPeriodUs = 28000;
  detectorConfig.glitchRejectUs = 22000;
  detectorConfig.goodPeriodsToLock = GOOD_PERIODS_TO_LOCK;
  detectorConfig.badPeriodsToUnlock = 6;
  detectorConfig.noSignalTimeoutUs = 125000;

  detectorStarted = photoSync.begin(detectorConfig);
  if (!detectorStarted) {
    Serial.println("Photoreceptor detector initialization failed");
    matrixUi.showAudioInitFailure();
    while (true) {
      audioOutput.service();
    }
  }

  startSession();
  Serial.println("Single click: carrier | Double click: volume");
  Serial.println("Hold 2 seconds: restart 20-minute session");
}

void loop() {
  M5.update();

  if (M5.BtnA.wasDoubleClicked()) {
    nextVolume();
  } else if (M5.BtnA.wasClicked()) {
    nextCarrier();
  }

  if (M5.BtnA.isPressed() &&
      M5.BtnA.pressedFor(2000) &&
      !holdHandled) {
    holdHandled = true;
    startSession();
  }
  if (!M5.BtnA.isPressed()) {
    holdHandled = false;
  }

  updatePhotoreceptor();

  // I2S always runs: live carrier during a 600-frame one-shot, zeros otherwise.
  audioOutput.service();
}