#ifdef USE_ESP32

#include "bus.h"

#include <algorithm>
#include <cstring>

#include <driver/gpio.h>
#include <driver/gpio_filter.h>
#include <driver/spi_slave.h>  // NOLINT
#include <esp_heap_caps.h>
#include <esp_rom_gpio.h>
#include <soc/spi_periph.h>

namespace esphome::mhi {

static constexpr spi_host_device_t HOST = SPI2_HOST;
// A multiple of 4 bytes, as DMA wants.
static constexpr size_t BUFFER_LEN = (FRAME_LEN_LONG + 3) & ~size_t{3};
// The clock is idle for about 30 ms between frames and runs at about 2 bytes per ms within one.
static constexpr uint32_t CLOCK_IDLE_NS = 1000000;
static constexpr TickType_t TIMEOUT = pdMS_TO_TICKS(10000);
static constexpr UBaseType_t QUEUE_LEN = 8;

bool Bus::start(uint8_t mosi_pin, uint8_t miso_pin, uint8_t clk_pin) {
  this->tx_ = static_cast<uint8_t *>(heap_caps_calloc(1, BUFFER_LEN, MALLOC_CAP_DMA));
  this->rx_ = static_cast<uint8_t *>(heap_caps_calloc(1, BUFFER_LEN, MALLOC_CAP_DMA));
  this->rmt_symbols_ = static_cast<rmt_symbol_word_t *>(
      heap_caps_calloc(SOC_RMT_MEM_WORDS_PER_CHANNEL, sizeof(rmt_symbol_word_t), MALLOC_CAP_INTERNAL));
  this->queue_ = xQueueCreate(QUEUE_LEN, sizeof(Received));
  this->lock_ = xSemaphoreCreateMutex();
  if (this->tx_ == nullptr || this->rx_ == nullptr || this->rmt_symbols_ == nullptr || this->queue_ == nullptr ||
      this->lock_ == nullptr)
    return false;

  spi_bus_config_t bus{};
  bus.mosi_io_num = mosi_pin;
  bus.miso_io_num = miso_pin;
  bus.sclk_io_num = clk_pin;
  bus.quadwp_io_num = -1;
  bus.quadhd_io_num = -1;
  bus.flags = SPICOMMON_BUSFLAG_GPIO_PINS | SPICOMMON_BUSFLAG_SLAVE;  // NOLINT
  spi_slave_interface_config_t device{};                              // NOLINT
  device.spics_io_num = -1;
  device.flags = SPI_SLAVE_BIT_LSBFIRST;  // NOLINT
  device.queue_size = 1;
  device.mode = 3;
  // The peripheral does not work without DMA.
  if (spi_slave_initialize(HOST, &bus, &device, SPI_DMA_CH_AUTO) != ESP_OK)  // NOLINT
    return false;
  // Deselected until the first clock idle.
  esp_rom_gpio_connect_in_signal(GPIO_MATRIX_CONST_ONE_INPUT, spi_periph_signal[HOST].spics_in, false);

  rmt_rx_channel_config_t rmt{};
  rmt.gpio_num = static_cast<gpio_num_t>(clk_pin);
  rmt.clk_src = RMT_CLK_SRC_DEFAULT;
  rmt.resolution_hz = 1000000;
  rmt.mem_block_symbols = SOC_RMT_MEM_WORDS_PER_CHANNEL;
  if (rmt_new_rx_channel(&rmt, &this->rmt_) != ESP_OK)
    return false;
  rmt_rx_event_callbacks_t callbacks{};
  callbacks.on_recv_done = Bus::on_clock_idle_;
  if (rmt_rx_register_event_callbacks(this->rmt_, &callbacks, this) != ESP_OK || rmt_enable(this->rmt_) != ESP_OK)
    return false;
  this->rmt_config_.signal_range_max_ns = CLOCK_IDLE_NS;

  // The RMT channel takes over the pin; keep it an input.
  gpio_config_t io{};
  io.mode = GPIO_MODE_INPUT;
  io.pin_bit_mask = 1ULL << clk_pin;
  gpio_config(&io);

#if SOC_GPIO_SUPPORT_PIN_GLITCH_FILTER
  // Fewer frame errors with it (hberntsen issue #33).
  gpio_pin_glitch_filter_config_t filter{};
  filter.clk_src = GLITCH_FILTER_CLK_SRC_DEFAULT;
  filter.gpio_num = static_cast<gpio_num_t>(clk_pin);
  gpio_glitch_filter_handle_t filter_handle;
  if (gpio_new_pin_glitch_filter(&filter, &filter_handle) != ESP_OK ||
      gpio_glitch_filter_enable(filter_handle) != ESP_OK)
    return false;
#endif

  return xTaskCreate(Bus::task_, "mhi", 3072, this, 10, &this->task_handle_) == pdPASS;
}

void Bus::set_frame(const Frame &frame, uint32_t sequence) {
  xSemaphoreTake(this->lock_, portMAX_DELAY);
  this->frame_ = frame;
  this->sequence_ = sequence;
  xSemaphoreGive(this->lock_);
}

bool Bus::receive(Received &out) { return xQueueReceive(this->queue_, &out, 0) == pdTRUE; }

bool IRAM_ATTR Bus::on_clock_idle_(rmt_channel_handle_t channel, const rmt_rx_done_event_data_t *data, void *context) {
  auto *bus = static_cast<Bus *>(context);
  BaseType_t woken = pdFALSE;
  // Chip select high then low: ends one transaction and starts the next.
  esp_rom_gpio_connect_in_signal(GPIO_MATRIX_CONST_ONE_INPUT, spi_periph_signal[HOST].spics_in, false);
  esp_rom_gpio_connect_in_signal(GPIO_MATRIX_CONST_ZERO_INPUT, spi_periph_signal[HOST].spics_in, false);
  rmt_receive(bus->rmt_, bus->rmt_symbols_, SOC_RMT_MEM_WORDS_PER_CHANNEL * sizeof(rmt_symbol_word_t),
              &bus->rmt_config_);
  vTaskNotifyGiveFromISR(bus->task_handle_, &woken);
  return woken == pdTRUE;
}

void Bus::task_(void *context) { static_cast<Bus *>(context)->run_(); }

void Bus::prepare_(bool even) {
  if (!this->active_.load()) {
    std::fill(this->tx_, this->tx_ + BUFFER_LEN, 0xFF);
    this->sent_sequence_ = 0;
    return;
  }
  // A new frame is taken only on even frames, so each one goes out twice; the AC acts on the pair.
  this->sent_sequence_ = 0;
  if (even && xSemaphoreTake(this->lock_, 0) == pdTRUE) {
    std::copy(this->frame_.begin(), this->frame_.end(), this->tx_);
    this->sent_sequence_ = this->sequence_;
    xSemaphoreGive(this->lock_);
  }
  this->tx_[DB14] = even ? 0x04 : 0x00;
  uint16_t sum = 0;
  for (size_t i = 0; i < CBH; i++)
    sum += this->tx_[i];
  this->tx_[CBH] = sum >> 8;
  this->tx_[CBL] = sum & 0xFF;
  for (size_t i = CBH; i < CBL2; i++)
    sum += this->tx_[i];
  this->tx_[CBL2] = sum & 0xFF;
}

bool Bus::valid_(const uint8_t *frame, size_t length) {
  if ((frame[SB0] & 0xFE) != 0x6C || frame[SB1] != 0x80 || frame[SB2] != 0x04)
    return false;
  uint16_t sum = 0;
  for (size_t i = 0; i < CBH; i++)
    sum += frame[i];
  if (frame[CBH] != (sum >> 8) || frame[CBL] != (sum & 0xFF))
    return false;
  if (length == FRAME_LEN_SHORT)
    return true;
  for (size_t i = CBH; i < CBL2; i++)
    sum += frame[i];
  return frame[CBL2] == (sum & 0xFF);
}

void Bus::run_() {
  spi_slave_transaction_t transaction{};  // NOLINT
  transaction.length = BUFFER_LEN * 8;
  transaction.tx_buffer = this->tx_;
  transaction.rx_buffer = this->rx_;
  bool even = false;

  // From here on a missed frame counts as an error.
  rmt_receive(this->rmt_, this->rmt_symbols_, SOC_RMT_MEM_WORDS_PER_CHANNEL * sizeof(rmt_symbol_word_t),
              &this->rmt_config_);

  while (true) {
    even = !even;
    this->prepare_(even);

    const uint32_t idles = ulTaskNotifyTake(pdTRUE, TIMEOUT);
    if (idles == 0) {
      // No clock for 10 s: the AC is unpowered or not connected.
      this->frame_errors_++;
      continue;
    }
    if (idles > 1 && this->active_.load())
      this->frame_errors_ += idles - 1;

    if (spi_slave_transmit(HOST, &transaction, TIMEOUT) != ESP_OK) {  // NOLINT
      this->frame_errors_++;
      continue;
    }
    const size_t length = transaction.trans_len / 8;
    if ((length != FRAME_LEN_SHORT && length != FRAME_LEN_LONG) || !Bus::valid_(this->rx_, length)) {
      this->frame_errors_++;
      continue;
    }

    Received received;
    std::fill(received.frame.begin(), received.frame.end(), 0xFF);
    std::copy(this->rx_, this->rx_ + length, received.frame.begin());
    received.length = length;
    received.sent_sequence = this->sent_sequence_;
    xQueueSend(this->queue_, &received, 0);
  }
}

}  // namespace esphome::mhi

#endif  // USE_ESP32
