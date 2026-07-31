#include "VieLightAudioOutput.h"

#include <math.h>

namespace {

constexpr int kAudioI2cSda = 25;
constexpr int kAudioI2cScl = 21;
constexpr int kAudioI2sWs = 19;
constexpr int kAudioI2sDout = 22;
constexpr int kAudioI2sBck = 33;

}  // namespace

bool VieLightAudioOutput::begin(uint16_t carrierHz, uint8_t volume) {
  carrierHz_ = carrierHz;
  volume_ = volume;

  initialized_ = hardware_.begin(kSampleRate,
                                 kAudioI2cSda,
                                 kAudioI2cScl,
                                 kAudioI2sWs,
                                 kAudioI2sDout,
                                 kAudioI2sBck,
                                 volume_,
                                 Wire);
  return initialized_;
}

void VieLightAudioOutput::setCarrierHz(uint16_t carrierHz) {
  carrierHz_ = carrierHz;
}

void VieLightAudioOutput::setVolume(uint8_t volume) {
  volume_ = volume;
  if (initialized_) {
    hardware_.setVolume(volume_);
  }
}

void VieLightAudioOutput::triggerPulse() {
  requestedPulseSequence_ = requestedPulseSequence_ + 1;
}

void VieLightAudioOutput::cancelPulse() {
  liveFramesRemaining_ = 0;
  handledPulseSequence_ = requestedPulseSequence_;
}

bool VieLightAudioOutput::service() {
  if (!initialized_) {
    return false;
  }

  const uint32_t requestedSequence = requestedPulseSequence_;
  if (requestedSequence != handledPulseSequence_) {
    handledPulseSequence_ = requestedSequence;
    liveFramesRemaining_ = kLiveFrames;
  }

  for (uint16_t frame = 0; frame < kBlockFrames; ++frame) {
    const int16_t sample = nextSample();
    block_[2 * frame] = sample;
    block_[2 * frame + 1] = sample;
  }

  return write(block_, sizeof(block_));
}

void VieLightAudioOutput::playCompletionSequence() {
  if (!initialized_) {
    return;
  }

  cancelPulse();
  static constexpr uint16_t kNoteFrames = kSampleRate / 5;  // 200 ms
  static int16_t note[kNoteFrames * kChannels];
  const uint16_t notes[] = {600, 900, 1200};

  for (const uint16_t noteHz : notes) {
    for (uint16_t frame = 0; frame < kNoteFrames; ++frame) {
      const float edge =
          0.5f - 0.5f * cosf(2.0f * PI * static_cast<float>(frame) /
                             static_cast<float>(kNoteFrames - 1));
      const float phase =
          2.0f * PI * static_cast<float>(noteHz) *
          static_cast<float>(frame) / static_cast<float>(kSampleRate);
      const int16_t sample =
          static_cast<int16_t>(kAmplitude * edge * sinf(phase));
      note[2 * frame] = sample;
      note[2 * frame + 1] = sample;
    }
    write(note, sizeof(note));
  }
}

bool VieLightAudioOutput::write(const int16_t* samples, size_t bytes) {
  const bool ok = hardware_.write(samples, bytes);
  if (!ok) {
    Serial.println("Audio write failed");
  }
  return ok;
}

int16_t VieLightAudioOutput::nextSample() {
  float envelope = 0.0f;
  if (liveFramesRemaining_ > 0) {
    const uint16_t emittedFrames = kLiveFrames - liveFramesRemaining_;
    envelope = 1.0f;

    if (emittedFrames < kRampFrames) {
      envelope = static_cast<float>(emittedFrames) /
                 static_cast<float>(kRampFrames);
    }
    if (liveFramesRemaining_ <= kRampFrames) {
      const float release =
          static_cast<float>(liveFramesRemaining_ - 1) /
          static_cast<float>(kRampFrames);
      if (release < envelope) {
        envelope = release;
      }
    }
    --liveFramesRemaining_;
  }

  const int16_t sample =
      static_cast<int16_t>(kAmplitude * envelope * sinf(phase_));

  phase_ +=
      2.0f * PI * static_cast<float>(carrierHz_) /
      static_cast<float>(kSampleRate);
  if (phase_ >= 2.0f * PI) {
    phase_ -= 2.0f * PI;
  }

  return sample;
}