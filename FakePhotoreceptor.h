#pragma once

#include <Arduino.h>

// Non-blocking proof-of-concept source for the same light transitions that
// will eventually come from the active-low GPIO detector.
class FakePhotoreceptor {
 public:
  enum class Edge : uint8_t {
    None,
    LightOn,
    LightOff,
  };

  struct Config {
    uint32_t periodUs = 25000;   // 40 Hz
    uint32_t activeUs = 12500;   // 50% duty cycle
  };

  void begin(const Config& config);
  void restart();
  void stop();

  // Call frequently. Returns at most one chronological transition per call.
  Edge update();

  bool isRunning() const;
  bool isLightPresent() const;

 private:
  Config config_;
  bool running_ = false;
  bool lightPresent_ = false;
  uint32_t nextTransitionUs_ = 0;
};
