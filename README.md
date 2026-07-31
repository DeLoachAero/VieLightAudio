# VieLightAudio

Firmware for an M5Stack Atom Matrix mounted on an Atomic Audio 3.5 Base and
synchronized to the active-low VieLight photoreceptor input.

## Project Goal
The VieLight photobiomodulation devices <https://www.vielight.com/brain-photobiomodulation-devices/>
in gamma wave mode use light energy at 810nm, 40hz, 50% duty cycle to stimulate the brain's
natural gamma waves to enhance focus and cognitive properties; their research indicates a positive
result for early Alzheimer's patients in helping the brain remove amyloid plaques, for example.

Other researchers have found similar results doing 40hz stimulation; for example, Harvard used
the GENUS device to show that having more than one kind of input enhances the gamma wave response.
The GENUS device uses a combination of audio plus visual stimulation for the two brain inputs.

The VieLight device has only one kind of stimulation: the IR LED lights located around the head
plus a special nasal light designed to shine through the thinner part of the skull behind the nose.

In this project, I use the Harvard notion that two inputs are stronger than one, and add
synchronized audio triggered in sync with the light pulses of the VieLight nasal module.  As with
the GENUS module, the audio is not a simple 40hz tone but rather a click/burst at the same 40hz, 50% duty cycle
the LEDs are using, where each 12.5msec burst uses a carrier tone of 150 or 200hz, user selectable.

## Advantages and Disadvantages
The entire project was inexpensive, around $50 in parts with the M5Stack Atom Matrix, the M5 Atom Audio Base 3.5,
and a long wave light filter to pass only the 810nm IR beam being the expensive components.  Considering the
cost of the VieLight itself, this is a pretty minor expense.

The addition of the audio showed a definite stronger effect on the user, so the Harvard idea of two
forms of stimulation being better than one seems to work even with the VieLight.  The hope is that
the resulting stronger gamma waves result in a higher degree of amyloid plaque clearance in the user.

Using the VieLight nasal LED means it is unavailable to use for its intended purpose for the 20 minute therapy session.
For that reason, I use the audio device in this project only every other session so that the nasal module can get normal use
for some of the time.

## Construction Notes
There are five physical elements in the project:
- a BPV11 phototransistor with a long wave filter in front of it to pass only the VieLight 810nm LED and not the visible red LED in the module;
- a small M5Stack prototype unit with a grove port and small circuit board containing 3 resistors and 1 capacitor, plus a jack for the photoreceptor module;
- an M5Stack Atom Matrix processor sitting on an M5 Atom Audio Base-3.5 for the audio output;
- and a small earbud-style headphone which doesn't get in the way of the VieLight headset.

### Photoreceptor
A BPV11 phototransistor was used to match the 810nm IR beam from the VieLight.  I put it into a small LED mount so that
I could use shrink tubing to seal a long wave light filter in front of it to prevent the visible light from the VieLight
module from interfering with the IR beam reception.  The finished module before soldering the wires looked like this:
![photoreceptor](images/phototransistor.jpg "BPV11 and IR Filter")

The IR beam is strong, but I found you could place the receptor and the nasal module touching or several inches apart
without causing synce issues.  In practice, I had some 3/8 inch cable flex tubing laying around that made for a
perfect light-weight solution to making it easy to plug in and remove the nasal module as needed.
![bpv11 test](images/bpv11%20test.jpg "BPV11 and VieLight touching")
![photoreceptor module](images/bpv11%20and%20vielight%20nasal.jpg "Photoreceptor module")

### Atom Matrix
The CPU is a small [M5Stack Atom Matrix](https://shop.m5stack.com/products/atom-matrix-esp32-development-kit)
sitting on an [Atomic Audio Base 3.5](https://shop.m5stack.com/products/atomic-audio-3-5-base) audio output module
Note the older Atom Matrix has since been replaced at M5Stack with the Atom Matrix v1.1 but that shouldn't matter for this project.

The Matrix was chosen so I could use the 5x5 LED matrix and button as a simple UI to select carrier frequency and audio volume,
along with an indicator as to whether the device is locked in sync with the VieLight.

### Prototype Module with Grove Port
The photoreceptor circuit does two things at once: creates a voltage divider to bring down the BPV11 output from the 5V input down to the
3.3 max voltage the Atom Matrix can accept over the grove port, adds a small capacitor to limit transient triggers, and sets the
output to low when light is received, so the Atom uses low input to see light is present, high when the IR beam is not present.
![wiring diagram](images/wiring%20diagram.png "Wiring diagram")

### Final Working Device
Here's a photo with all of the physical components of the project:
![final device](images/four%20components.jpg "Final device")

## Code
The code was entirely generated by ChatGPT Codex 5.6 Sol over a series of proof-of-concept projects.  Getting the audio precisely
synced with the VieLight beam required several iterations to get right, but as you can see from this oscilloscope photo the
final code nailed it-- audio carrier pulse at the bottom is seen when the light trigger at the top goes low, and the photoreceptor
is seeing very clean 40hz pulses.
![oscope output](images/oscope.jpg "Oscilloscope output")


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