#include "LowLatencyAudioHardware.h"

namespace {

constexpr uint8_t kCodecAddress = 0x18;
constexpr uint8_t kIoExpanderAddress = 0x43;
constexpr uint8_t kIoPushPullRegister = 0x07;
constexpr uint8_t kIoDirectionRegister = 0x03;
constexpr uint8_t kIoOutputRegister = 0x05;
constexpr uint8_t kIoPullupRegister = 0x0D;

}  // namespace

bool LowLatencyAudioHardware::begin(uint32_t sampleRate,
                                    int i2cSda,
                                    int i2cScl,
                                    int i2sWs,
                                    int i2sDout,
                                    int i2sBck,
                                    uint8_t volume,
                                    TwoWire& wire) {
  wire_ = &wire;
  wire_->begin(i2cSda, i2cScl, 100000U);

  if (!beginI2s(sampleRate, i2sWs, i2sDout, i2sBck) ||
      !beginCodec(sampleRate) ||
      !beginIoExpander() ||
      !setVolume(volume) ||
      !setMute(false)) {
    return false;
  }

  initialized_ = true;
  return true;
}

bool LowLatencyAudioHardware::beginI2s(uint32_t sampleRate,
                                       int ws,
                                       int dout,
                                       int bck) {
  i2s_chan_config_t channelConfig =
      I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_AUTO, I2S_ROLE_MASTER);
  channelConfig.dma_desc_num = kDmaDescriptorCount;
  channelConfig.dma_frame_num = kDmaFramesPerDescriptor;
  channelConfig.auto_clear = true;
  channelConfig.auto_clear_before_cb = false;

  if (i2s_new_channel(&channelConfig, &txChannel_, nullptr) != ESP_OK) {
    txChannel_ = nullptr;
    return false;
  }

  i2s_std_config_t streamConfig = {
      .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(sampleRate),
      .slot_cfg =
          I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT,
                                              I2S_SLOT_MODE_STEREO),
      .gpio_cfg =
          {
              .mclk = I2S_GPIO_UNUSED,
              .bclk = static_cast<gpio_num_t>(bck),
              .ws = static_cast<gpio_num_t>(ws),
              .dout = static_cast<gpio_num_t>(dout),
              .din = I2S_GPIO_UNUSED,
              .invert_flags =
                  {
                      .mclk_inv = false,
                      .bclk_inv = false,
                      .ws_inv = false,
                  },
          },
  };

  if (i2s_channel_init_std_mode(txChannel_, &streamConfig) != ESP_OK ||
      i2s_channel_enable(txChannel_) != ESP_OK) {
    i2s_del_channel(txChannel_);
    txChannel_ = nullptr;
    return false;
  }
  return true;
}

bool LowLatencyAudioHardware::beginCodec(uint32_t sampleRate) {
  es8311_set_twowire(wire_);
  codec_ = es8311_create(static_cast<i2c_port_t>(0), kCodecAddress);
  if (codec_ == nullptr) {
    return false;
  }

  es8311_clock_config_t clockConfig = {
      .mclk_inverted = false,
      .sclk_inverted = false,
      .mclk_from_mclk_pin = false,
      .mclk_frequency = 0,
      .sample_frequency = static_cast<int>(sampleRate),
  };

  return es8311_init(codec_,
                     &clockConfig,
                     ES8311_RESOLUTION_32,
                     ES8311_RESOLUTION_32) == ESP_OK &&
         es8311_microphone_config(codec_, false) == ESP_OK &&
         es8311_microphone_gain_set(codec_, ES8311_MIC_GAIN_0DB) == ESP_OK;
}

bool LowLatencyAudioHardware::beginIoExpander() {
  return writeRegister(kIoExpanderAddress, kIoPushPullRegister, 0x00) &&
         writeRegister(kIoExpanderAddress, kIoPullupRegister, 0xFF) &&
         writeRegister(kIoExpanderAddress, kIoDirectionRegister, 0x6F) &&
         writeRegister(kIoExpanderAddress, kIoOutputRegister, 0xFF);
}

bool LowLatencyAudioHardware::setVolume(uint8_t volume) {
  return codec_ != nullptr &&
         volume <= 100 &&
         es8311_voice_volume_set(codec_, volume, nullptr) == ESP_OK;
}

bool LowLatencyAudioHardware::setMute(bool mute) {
  return wire_ != nullptr &&
         writeRegister(kIoExpanderAddress,
                       kIoOutputRegister,
                       mute ? 0x00 : 0xFF);
}

bool LowLatencyAudioHardware::write(const int16_t* samples, size_t bytes) {
  if (!initialized_ || txChannel_ == nullptr) {
    return false;
  }

  size_t bytesWritten = 0;
  return i2s_channel_write(txChannel_,
                           samples,
                           bytes,
                           &bytesWritten,
                           portMAX_DELAY) == ESP_OK &&
         bytesWritten == bytes;
}

bool LowLatencyAudioHardware::writeRegister(uint8_t address,
                                            uint8_t reg,
                                            uint8_t value) {
  wire_->beginTransmission(address);
  wire_->write(reg);
  wire_->write(value);
  return wire_->endTransmission() == 0;
}