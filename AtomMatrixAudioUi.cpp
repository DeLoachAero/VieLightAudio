#include "AtomMatrixAudioUi.h"

AtomMatrixAudioUi::AtomMatrixAudioUi()
    : pixels_(kLedCount, kDataPin, NEO_GRB + NEO_KHZ800) {}

void AtomMatrixAudioUi::begin(uint8_t brightness) {
  pixels_.begin();
  pixels_.setBrightness(brightness);
  pixels_.clear();
  pixels_.show();
  begun_ = true;
  dirty_ = true;
  hasDisplayedModel_ = false;
}

void AtomMatrixAudioUi::render(const Model& model) {
  if (!begun_) {
    return;
  }

  if (!dirty_ && hasDisplayedModel_ &&
      modelsEqual(model, displayedModel_)) {
    return;
  }

  if (model.status == Status::Error) {
    paintError();
  } else {
    paint(model);
  }
  pixels_.show();

  displayedModel_ = model;
  hasDisplayedModel_ = true;
  dirty_ = false;
}

void AtomMatrixAudioUi::invalidate() {
  dirty_ = true;
}

void AtomMatrixAudioUi::showAudioInitFailure() {
  Model errorModel;
  errorModel.status = Status::Error;
  render(errorModel);
}

uint8_t AtomMatrixAudioUi::xyToIndex(uint8_t x, uint8_t y) {
  return y * kWidth + x;
}

bool AtomMatrixAudioUi::modelsEqual(const Model& left, const Model& right) {
  return left.volumeIndex == right.volumeIndex &&
         left.volumeCount == right.volumeCount &&
         left.carrierIndex == right.carrierIndex &&
         left.status == right.status;
}

void AtomMatrixAudioUi::paint(const Model& model) {
  pixels_.clear();

  const uint32_t dimBlue = pixels_.Color(0, 0, 3);
  const uint32_t blue = pixels_.Color(0, 0, 28);
  const uint32_t green = pixels_.Color(0, 28, 0);
  const uint32_t amber = pixels_.Color(28, 10, 0);
  const uint32_t red = pixels_.Color(28, 0, 0);

  // The left column is a bottom-up, five-step volume bar.
  const uint8_t visibleLevels =
      model.volumeCount < kHeight ? model.volumeCount : kHeight;
  for (uint8_t level = 0; level < kHeight; ++level) {
    const bool levelExists = level < visibleLevels;
    const bool levelSelected = levelExists && level <= model.volumeIndex;
    pixels_.setPixelColor(
        xyToIndex(0, kHeight - 1 - level),
        levelSelected ? blue : (levelExists ? dimBlue : 0));
  }

  // The two separated right-column pixels represent 150 Hz and 200 Hz.
  pixels_.setPixelColor(xyToIndex(4, 0),
                        model.carrierIndex == 0 ? blue : dimBlue);
  pixels_.setPixelColor(xyToIndex(4, 4),
                        model.carrierIndex == 1 ? blue : dimBlue);

  uint32_t statusColor = red;
  if (model.status == Status::Acquiring) {
    statusColor = amber;
  } else if (model.status == Status::Locked) {
    statusColor = green;
  }

  // A three-pixel vertical bar is easier to identify at a quick glance than
  // the original single center pixel.
  for (uint8_t y = 1; y <= 3; ++y) {
    pixels_.setPixelColor(xyToIndex(2, y), statusColor);
  }
}

void AtomMatrixAudioUi::paintError() {
  pixels_.clear();
  const uint32_t red = pixels_.Color(64, 0, 0);
  for (uint8_t i = 0; i < kWidth; ++i) {
    pixels_.setPixelColor(xyToIndex(i, i), red);
    pixels_.setPixelColor(xyToIndex(kWidth - 1 - i, i), red);
  }
}
