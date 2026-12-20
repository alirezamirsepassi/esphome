#pragma once

#ifdef USE_ESP32

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

#include <driver/rmt_rx.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

namespace esphome::mhi {

static constexpr size_t FRAME_LEN_SHORT = 20;
static constexpr size_t FRAME_LEN_LONG = 33;

// Byte offsets in a frame, named as in absalom-muc's protocol notes.
enum FrameIndex : uint8_t {
  SB0 = 0,
  SB1 = 1,
  SB2 = 2,
  DB0 = 3,
  DB1 = 4,
  DB2 = 5,
  DB3 = 6,
  DB4 = 7,
  DB5 = 8,
  DB6 = 9,
  DB7 = 10,
  DB8 = 11,
  DB9 = 12,
  DB10 = 13,
  DB11 = 14,
  DB12 = 15,
  DB13 = 16,
  DB14 = 17,
  CBH = 18,
  CBL = 19,
  DB15 = 20,
  DB16 = 21,
  DB17 = 22,
  CBL2 = 32,
};

using Frame = std::array<uint8_t, FRAME_LEN_LONG>;

/// A validated frame from the AC.
struct Received {
  Frame frame;
  uint8_t length;
  /// The sequence number of the board's frame that went out in the same exchange; 0 when it carried nothing new.
  uint32_t sent_sequence;
};

/// The CNS link: the AC is the SPI controller and clocks a frame about 30 times a second; the board answers in the
/// same exchange as the SPI device, with the ESP32's SPI peripheral and DMA in its own task. The bus has no chip
/// select, so the RMT peripheral watches the clock for 1 ms of idle and toggles the peripheral's internal chip-select
/// signal between frames. This approach is hberntsen's (github.com/hberntsen/mhi-ac-ctrl-esp32), proven on this
/// protocol.
class Bus {
 public:
  bool start(uint8_t mosi_pin, uint8_t miso_pin, uint8_t clk_pin);

  /// The frame to send from now on, from the next even frame (each frame goes out twice).
  void set_frame(const Frame &frame, uint32_t sequence);
  /// While inactive the board answers with all bytes 0xFF, which the AC ignores; it only listens.
  void set_active(bool active) { this->active_.store(active); }
  bool receive(Received &out);
  uint32_t frame_errors() const { return this->frame_errors_.load(); }

 protected:
  static bool on_clock_idle_(rmt_channel_handle_t channel, const rmt_rx_done_event_data_t *data, void *context);
  static void task_(void *context);
  void run_();
  void prepare_(bool even);
  static bool valid_(const uint8_t *frame, size_t length);

  uint8_t *tx_{nullptr};
  uint8_t *rx_{nullptr};
  rmt_channel_handle_t rmt_{nullptr};
  rmt_receive_config_t rmt_config_{};
  rmt_symbol_word_t *rmt_symbols_{nullptr};
  TaskHandle_t task_handle_{nullptr};
  QueueHandle_t queue_{nullptr};
  SemaphoreHandle_t lock_{nullptr};

  Frame frame_{};
  uint32_t sequence_{0};
  uint32_t sent_sequence_{0};
  std::atomic<bool> active_{true};
  std::atomic<uint32_t> frame_errors_{0};
};

}  // namespace esphome::mhi

#endif  // USE_ESP32
