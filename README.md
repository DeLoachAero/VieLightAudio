# VieLightAudio

Firmware for an M5Stack Atom Matrix mounted on an Atomic Audio 3.5 Base and
synchronized to the active-low VieLight photoreceptor input.

## Photoreceptor-synchronized audio model

`PhotoSyncDetector` observes the active-low Grove GPIO26 input and qualifies
the waveform before it can trigger audio:

- Light on / GPIO low transition every 25 ms
- Light off / GPIO high transition about 12.5 ms later
- Valid acquisition range of 22-28 ms per period
- Eight consecutive valid periods required to lock
- Six invalid periods required to release lock
- 125 ms without an accepted edge reports no signal

Every accepted light-on transition while locked triggers a one-shot audio
window. The audio output does not generate its own repeating 40 Hz clock and
deliberately ignores the light-off transition for gating. Instead, it emits
exactly 600 live 48 kHz frames:

`600 frames / 48,000 frames per second = 12.5 ms`

The 150 Hz or 200 Hz oscillator phase continues advancing during the silent
half of the cycle. I2S also remains active continuously, writing zero-valued
samples between triggered windows. Consequently, every cycle is re-anchored
by a qualified photoreceptor light-on edge without accumulating frequency
error.

The application writes 64-frame stereo blocks:

`64 frames * 4 bytes = 256 bytes = 1.333 ms at 48 kHz`

The project uses a transmit-only I2S channel with four 64-frame DMA
descriptors. Its total DMA capacity is 256 frames, or 5.33 ms at 48 kHz. This
replaces the Arduino I2S default of six 240-frame descriptors that produced
about 16 ms of measured physical output latency. The new physical latency must
be verified on the oscilloscope; descriptor capacity is an upper bound, not a
guarantee of measured codec-output delay.

The measured receptor-edge-to-physical-audio delay with this queue is 6 ms.
After detector lock, each accepted edge therefore arms one packet 6,000 us
before the predicted next light-on edge. This compensates the stable output
pipeline delay at the connector. If the optical waveform stops abruptly, the
one packet already armed for the next predicted edge can still play; no
subsequent packets are scheduled.

## Code organization

- `PhotoSyncDetector.h/.cpp` owns GPIO edge capture, chatter rejection,
  frequency/duty measurement, and lock qualification.
- `VieLightAudioOutput.h/.cpp` owns the continuously advancing carrier
  oscillator, 600-frame one-shot, small PCM blocks, volume, carrier selection,
  and completion tones.
- `LowLatencyAudioHardware.h/.cpp` initializes the Atomic Audio codec and its
  shallow, project-owned I2S DMA queue without modifying installed libraries.
- `AtomMatrixAudioUi.h/.cpp` owns NeoPixel setup, brightness, geometry, colors,
  view-model caching, and display patterns.
- `VieLightAudio.ino` connects controls, preferences, the 20-minute session,
  qualified detector events, audio output, and UI.

Only qualified events are forwarded to audio:

```cpp
if (newActiveEdge &&
    detectorStatus.state == PhotoSyncDetector::LockState::Locked &&
    detectorStatus.periodInRange) {
  audioOutput.triggerPulse();
}
```

Do not connect the raw GPIO ISR directly to `triggerPulse()`: doing so would
bypass chatter rejection and lock qualification.

`FakePhotoreceptor.h/.cpp` remain in the sketch folder as legacy bench-test
helpers but are no longer included by the application.

## Session lifecycle

A restart arms the application but does not start the treatment clock. The
20-minute minimum begins when the detector first reaches qualified 40 Hz lock.
After that minimum has elapsed, synchronized audio continues until the detector
reports `NO_SIGNAL`. Completion tones then play about 125 ms after the optical
waveform disappears. This accommodates delayed VieLight startup and small
variation in the VieLight device's own session duration.

## Controls

- Single click: toggle 150/200 Hz carrier
- Double click: advance through five audible codec levels (60, 65, 70, 75, 80)
- Hold for two seconds: restart the 20-minute session

The selected carrier frequency and volume level are saved to ESP32 flash and
restored after power cycling.

## Matrix display

- Left column: volume level (one to five blue pixels)
- Upper-right pixel: 150 Hz
- Lower-right pixel: 200 Hz
- Center three-pixel vertical bar:
  - Amber: pulse detected, acquiring lock
  - Green: pulse present and locked
  - Red: pulse absent
- Red X: audio or photoreceptor initialization failed

## Grove wiring

- Black: GND
- Red: 5 V
- Yellow: GPIO26 active-low signal
- White: GPIO32 unused

## Dependencies

- M5Unified
- Adafruit NeoPixel
- M5EchoBase