#pragma once
#include <cstddef>
#include <cstdint>
#define ESP_IDF_VERSION_VAL(a, b, c) (((a) << 16) | ((b) << 8) | (c))
#define ESP_IDF_VERSION ESP_IDF_VERSION_VAL(4, 4, 0)
using i2s_port_t = int;
using i2s_mode_t = int;
using i2s_comm_format_t = int;
enum {
    I2S_MODE_MASTER = 1, I2S_MODE_TX = 2, I2S_COMM_FORMAT_STAND_MSB, I2S_COMM_FORMAT_STAND_I2S, I2S_BITS_PER_SAMPLE_16BIT,
    I2S_CHANNEL_FMT_RIGHT_LEFT, ESP_INTR_FLAG_LEVEL1, I2S_MCLK_MULTIPLE_256, I2S_BITS_PER_CHAN_DEFAULT, ESP_OK = 0,
    I2S_PIN_NO_CHANGE = -1, ESP_ERR_NO_MEM = 0x101, ESP_ERR_INVALID_STATE = 0x103,
};
struct i2s_pin_config_t {
    int mck_io_num, bck_io_num, ws_io_num, data_out_num, data_in_num;
};
struct i2s_config_t {
    int mode, sample_rate, bits_per_sample, channel_format, communication_format, intr_alloc_flags, dma_buf_count, dma_buf_len;
    int use_apll, tx_desc_auto_clear, fixed_mclk, mclk_multiple, bits_per_chan;
};
int i2s_set_pin(int, const i2s_pin_config_t *);
int i2s_set_sample_rates(int, int);
int i2s_driver_install(int, const i2s_config_t *, int, void *);
int i2s_zero_dma_buffer(int);
void i2s_driver_uninstall(int);
int i2s_write(int, const void *, size_t, size_t *, int);
