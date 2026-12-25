#include <driver/gpio.h>
#include <driver/ledc.h>
#include <driver/spi_master.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <algorithm>
#include <initializer_list>
#include "installer.h"

// SDC2: 240x240 ST7789, pins as reported by other owners. The panel's CS is tied to ground.
constexpr gpio_num_t SCLK = GPIO_NUM_1, MOSI = GPIO_NUM_2, DC = GPIO_NUM_0, RST = GPIO_NUM_3, LIGHT = GPIO_NUM_5;

namespace panel {

static spi_device_handle_t spi;
static uint16_t* pixels[2];
static spi_transaction_t sending[2];
static int turn = 0, waiting = 0, next = 0, left = 0, right = 0;

static void write(const void* data, size_t bytes, bool isData) {
  gpio_set_level(DC, isData);
  spi_transaction_t t = {};
  t.length = bytes * 8;
  t.tx_buffer = data;
  spi_device_polling_transmit(spi, &t);
}
static void command(uint8_t c, std::initializer_list<uint8_t> data = {}) {
  write(&c, 1, false);
  if (data.size()) write(data.begin(), data.size(), true);
}
static void pause(int ms) { vTaskDelay(pdMS_TO_TICKS(ms) + 1); }

void begin() {
  ledc_timer_config_t timer = {};
  timer.speed_mode = LEDC_LOW_SPEED_MODE;
  timer.duty_resolution = LEDC_TIMER_10_BIT;
  timer.timer_num = LEDC_TIMER_0;
  timer.freq_hz = 5000;
  timer.clk_cfg = LEDC_AUTO_CLK;
  ledc_timer_config(&timer);
  ledc_channel_config_t light = {};
  light.gpio_num = LIGHT;
  light.speed_mode = LEDC_LOW_SPEED_MODE;
  light.channel = LEDC_CHANNEL_0;
  light.timer_sel = LEDC_TIMER_0;
  light.duty = 1023;  // off until there is something to show: low is bright
  ledc_channel_config(&light);

  gpio_config_t out = {};
  out.pin_bit_mask = 1ULL << DC | 1ULL << RST;
  out.mode = GPIO_MODE_OUTPUT;
  gpio_config(&out);
  spi_bus_config_t bus = {};
  bus.sclk_io_num = SCLK;
  bus.mosi_io_num = MOSI;
  bus.miso_io_num = bus.quadwp_io_num = bus.quadhd_io_num = -1;
  bus.max_transfer_sz = WIDTH * ROWS * 2;
  ESP_ERROR_CHECK(spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO));
  spi_device_interface_config_t dev = {};
  dev.mode = 3;
  dev.clock_speed_hz = 40000000;
  dev.spics_io_num = -1;
  dev.queue_size = 2;
  ESP_ERROR_CHECK(spi_bus_add_device(SPI2_HOST, &dev, &spi));
  for (uint16_t*& p : pixels) p = static_cast<uint16_t*>(heap_caps_malloc(WIDTH * ROWS * 2, MALLOC_CAP_DMA));

  gpio_set_level(RST, 1); pause(5);
  gpio_set_level(RST, 0); pause(20);
  gpio_set_level(RST, 1); pause(150);
  command(0x11); pause(120);  // wake
  command(0x3A, {0x55});      // 16-bit colour
  command(0x36, {0x00});      // no rotation, RGB order
  command(0x21);              // this panel shows inverted colours otherwise
  command(0x13);
  command(0x29);
}

void brightness(int percent) {
  ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, 1023 - std::clamp(percent, 0, 100) * 1023 / 100);
  ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0);
}

// The rows go out by themselves while the next ones are drawn into the other buffer.
static void finish() {
  spi_transaction_t* done;
  spi_device_get_trans_result(spi, &done, portMAX_DELAY);
  waiting--;
}

uint16_t* buffer() { return pixels[turn]; }

void send(int top, int from, int to) {
  if (top != next || from != left || to != right || top == 0) {  // the panel carries on downwards by itself, unless the place changes
    while (waiting) finish();
    command(0x2A, {0, uint8_t(from), 0, uint8_t(to - 1)});
    command(0x2B, {0, uint8_t(top), 0, WIDTH - 1});
    command(0x2C);
    gpio_set_level(DC, 1);
    left = from; right = to;
  }
  next = top + ROWS;
  sending[turn] = {};
  sending[turn].length = (to - from) * ROWS * 16;
  sending[turn].tx_buffer = pixels[turn];
  spi_device_queue_trans(spi, &sending[turn], portMAX_DELAY);
  waiting++;
  turn ^= 1;
  if (waiting == 2) finish();  // the other buffer must be free before anyone draws in it
}

}  // namespace panel
