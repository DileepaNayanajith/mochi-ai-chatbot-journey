#pragma once
// I2S microphone (INMP441) and speaker (MAX98357A) wrapper.
// Uses the legacy driver on Arduino 2.x (ESP-IDF 4.4) and the i2s_std driver
// on Arduino 3+/ESP-IDF 5+ (needed for the wake-word build).
#include <Arduino.h>
#include "pins.h"

#if ESP_IDF_VERSION_MAJOR >= 5
#include <driver/i2s_std.h>
static i2s_chan_handle_t micCh = nullptr, spkCh = nullptr;

inline bool audioBegin(int micRate, int spkRate) {
  i2s_chan_config_t rc = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
  rc.dma_desc_num = 6;
  rc.dma_frame_num = 240;
  if (i2s_new_channel(&rc, nullptr, &micCh) != ESP_OK)
    return false;
  i2s_std_config_t m = {};
  m.clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(micRate);
  m.slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_MONO);
  m.slot_cfg.slot_mask = I2S_STD_SLOT_LEFT; // L/R tied to GND
  m.gpio_cfg.mclk = I2S_GPIO_UNUSED;
  m.gpio_cfg.bclk = (gpio_num_t)PIN_MIC_BCLK;
  m.gpio_cfg.ws = (gpio_num_t)PIN_MIC_WS;
  m.gpio_cfg.dout = I2S_GPIO_UNUSED;
  m.gpio_cfg.din = (gpio_num_t)PIN_MIC_SD;
  if (i2s_channel_init_std_mode(micCh, &m) != ESP_OK || i2s_channel_enable(micCh) != ESP_OK)
    return false;

  i2s_chan_config_t tc = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_1, I2S_ROLE_MASTER);
  tc.dma_desc_num = 6;
  tc.dma_frame_num = 240;
  tc.auto_clear = true;
  if (i2s_new_channel(&tc, &spkCh, nullptr) != ESP_OK)
    return false;
  i2s_std_config_t s = {};
  s.clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(spkRate);
  s.slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO);
  s.gpio_cfg.mclk = I2S_GPIO_UNUSED;
  s.gpio_cfg.bclk = (gpio_num_t)PIN_SPK_BCLK;
  s.gpio_cfg.ws = (gpio_num_t)PIN_SPK_LRC;
  s.gpio_cfg.dout = (gpio_num_t)PIN_SPK_DIN;
  s.gpio_cfg.din = I2S_GPIO_UNUSED;
  return i2s_channel_init_std_mode(spkCh, &s) == ESP_OK && i2s_channel_enable(spkCh) == ESP_OK;
}
inline void micRead(void *buf, size_t bytes, size_t *got, uint32_t ms) {
  *got = 0;
  i2s_channel_read(micCh, buf, bytes, got, ms);
}
inline void spkWrite(const void *buf, size_t bytes, uint32_t ms) {
  size_t w;
  i2s_channel_write(spkCh, buf, bytes, &w, ms);
}
inline bool spkSetRate(int rate) {
  i2s_std_clk_config_t c = I2S_STD_CLK_DEFAULT_CONFIG(rate);
  i2s_channel_disable(spkCh);
  bool ok = i2s_channel_reconfig_std_clock(spkCh, &c) == ESP_OK;
  i2s_channel_enable(spkCh);
  return ok;
}
inline void spkClear() {} // auto_clear outputs silence once data stops

#else
#include <driver/i2s.h>
inline bool audioBus(bool input, int rate) {
  i2s_port_t port = input ? I2S_NUM_0 : I2S_NUM_1;
  i2s_config_t c = {};
  c.mode = i2s_mode_t(I2S_MODE_MASTER | (input ? I2S_MODE_RX : I2S_MODE_TX));
  c.sample_rate = rate;
  c.bits_per_sample = input ? I2S_BITS_PER_SAMPLE_32BIT : I2S_BITS_PER_SAMPLE_16BIT;
  c.channel_format = input ? I2S_CHANNEL_FMT_ONLY_LEFT : I2S_CHANNEL_FMT_RIGHT_LEFT;
  c.communication_format = I2S_COMM_FORMAT_STAND_I2S;
  c.dma_buf_count = 6;
  c.dma_buf_len = 240;
  c.tx_desc_auto_clear = true;
  i2s_pin_config_t pins = {};
  pins.mck_io_num = I2S_PIN_NO_CHANGE;
  pins.bck_io_num = input ? PIN_MIC_BCLK : PIN_SPK_BCLK;
  pins.ws_io_num = input ? PIN_MIC_WS : PIN_SPK_LRC;
  pins.data_in_num = input ? PIN_MIC_SD : I2S_PIN_NO_CHANGE;
  pins.data_out_num = input ? I2S_PIN_NO_CHANGE : PIN_SPK_DIN;
  return i2s_driver_install(port, &c, 0, nullptr) == ESP_OK &&
         i2s_set_pin(port, &pins) == ESP_OK;
}
inline bool audioBegin(int micRate, int spkRate) {
  return audioBus(true, micRate) && audioBus(false, spkRate);
}
inline void micRead(void *buf, size_t bytes, size_t *got, uint32_t ms) {
  *got = 0;
  i2s_read(I2S_NUM_0, buf, bytes, got, pdMS_TO_TICKS(ms));
}
inline void spkWrite(const void *buf, size_t bytes, uint32_t ms) {
  size_t w;
  i2s_write(I2S_NUM_1, buf, bytes, &w, pdMS_TO_TICKS(ms));
}
inline bool spkSetRate(int rate) { return i2s_set_sample_rates(I2S_NUM_1, rate) == ESP_OK; }
inline void spkClear() { i2s_zero_dma_buffer(I2S_NUM_1); }
#endif
