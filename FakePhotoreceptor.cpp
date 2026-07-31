#include "FakePhotoreceptor.h"

void FakePhotoreceptor::begin(const Config& config) {
  config_ = config;
  if (config_.periodUs < 2) {
    config_.periodUs = 2;
  }
  if (config_.activeUs == 0 || config_.activeUs >= config_.periodUs) {
    config_.activeUs = config_.periodUs / 2;
  }
  restart();
}

void FakePhotoreceptor::restart() {
  running_ = true;
  lightPresent_ = false;
  // The first update emits a light-on edge immediately.
  nextTransitionUs_ = micros();
}

void FakePhotoreceptor::stop() {
  running_ = false;
  lightPresent_ = false;
}

FakePhotoreceptor::Edge FakePhotoreceptor::update() {
  if (!running_) {
    return Edge::None;
  }

  const uint32_t nowUs = micros();
  if (static_cast<int32_t>(nowUs - nextTransitionUs_) < 0) {
    return Edge::None;
  }

  lightPresent_ = !lightPresent_;
  if (lightPresent_) {
    nextTransitionUs_ += config_.activeUs;
    return Edge::LightOn;
  }

  nextTransitionUs_ += config_.periodUs - config_.activeUs;
  return Edge::LightOff;
}

bool FakePhotoreceptor::isRunning() const {
  return running_;
}

bool FakePhotoreceptor::isLightPresent() const {
  return lightPresent_;
}
